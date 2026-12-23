import { NextResponse } from "next/server";
import { KakaoApiError, listKakaoCalendarEvents, refreshKakaoToken } from "@/lib/kakao-oauth";
import { query } from "@/lib/db";
import { encryptToken, decryptToken } from "@/lib/crypto";
import { recordAccessBeforeUse } from "@/lib/audit";
import { getSessionUser } from "@/lib/session";

type Connection = {
  id: string;
  access_token_encrypted: Buffer;
  refresh_token_encrypted: Buffer | null;
};

/** Example of the whole chain end to end: authenticate the caller, find their stored connection,
 * log the intent to use it, THEN decrypt and use the token, refreshing and re-storing it if
 * expired. This is the one pattern every future provider/action route should copy. */
export async function GET() {
  const user = await getSessionUser();
  if (!user) {
    return NextResponse.json({ error: "not_signed_in" }, { status: 401 });
  }

  const { rows } = await query<Connection>(
    `select id, access_token_encrypted, refresh_token_encrypted
     from oauth_connections where user_id = $1 and provider = 'kakao'`,
    [user.id]
  );
  const connection = rows[0];
  if (!connection) {
    return NextResponse.json({ error: "kakao_not_connected" }, { status: 404 });
  }

  // Audit log write happens before any token is read or used, and the request is aborted if it
  // fails -- see recordAccessBeforeUse's doc comment.
  await recordAccessBeforeUse({
    userId: user.id,
    connectionId: connection.id,
    action: "calendar.events.list",
  });

  const accessToken = await decryptToken(connection.access_token_encrypted);
  try {
    const events = await listKakaoCalendarEvents(accessToken);
    return NextResponse.json({ events });
  } catch (err: unknown) {
    const isUnauthorized = err instanceof KakaoApiError && err.status === 401;
    if (!isUnauthorized || !connection.refresh_token_encrypted) {
      return NextResponse.json({ error: "calendar_fetch_failed" }, { status: 502 });
    }

    // Access token expired: refresh it, store the new one, and retry once. Still logged before
    // use above; this just extends that same already-recorded access.
    const refreshToken = await decryptToken(connection.refresh_token_encrypted);
    const refreshed = await refreshKakaoToken(refreshToken);
    const newAccessTokenEnc = await encryptToken(refreshed.access_token);
    const newRefreshTokenEnc = refreshed.refresh_token ? await encryptToken(refreshed.refresh_token) : null;
    await query(
      `update oauth_connections set
         access_token_encrypted = $1,
         refresh_token_encrypted = coalesce($2, refresh_token_encrypted),
         expires_at = $3,
         updated_at = now()
       where id = $4`,
      [
        newAccessTokenEnc,
        newRefreshTokenEnc,
        new Date(Date.now() + refreshed.expires_in * 1000).toISOString(),
        connection.id,
      ]
    );

    const events = await listKakaoCalendarEvents(refreshed.access_token);
    return NextResponse.json({ events });
  }
}
