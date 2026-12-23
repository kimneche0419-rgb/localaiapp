import { NextResponse } from "next/server";
import { google } from "googleapis";
import { googleOAuthClient } from "@/lib/google-oauth";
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
     from oauth_connections where user_id = $1 and provider = 'google'`,
    [user.id]
  );
  const connection = rows[0];
  if (!connection) {
    return NextResponse.json({ error: "google_not_connected" }, { status: 404 });
  }

  // Audit log write happens before any token is read or used, and the request is aborted if it
  // fails -- see recordAccessBeforeUse's doc comment.
  await recordAccessBeforeUse({
    userId: user.id,
    connectionId: connection.id,
    action: "calendar.events.list",
  });

  const accessToken = await decryptToken(connection.access_token_encrypted);
  const oauth2Client = googleOAuthClient();
  oauth2Client.setCredentials({ access_token: accessToken });

  const calendar = google.calendar({ version: "v3", auth: oauth2Client });
  try {
    const { data } = await calendar.events.list({
      calendarId: "primary",
      timeMin: new Date().toISOString(),
      maxResults: 10,
      singleEvents: true,
      orderBy: "startTime",
    });
    return NextResponse.json({ events: data.items ?? [] });
  } catch (err: unknown) {
    const status = err && typeof err === "object" && "code" in err ? err.code : undefined;
    if (status !== 401 || !connection.refresh_token_encrypted) {
      return NextResponse.json({ error: "calendar_fetch_failed" }, { status: 502 });
    }

    // Access token expired: refresh it, store the new one, and retry once. Still logged before
    // use above; this just extends that same already-recorded access.
    const refreshToken = await decryptToken(connection.refresh_token_encrypted);
    oauth2Client.setCredentials({ refresh_token: refreshToken });
    const { credentials } = await oauth2Client.refreshAccessToken();
    if (!credentials.access_token) {
      return NextResponse.json({ error: "token_refresh_failed" }, { status: 502 });
    }
    const newAccessTokenEnc = await encryptToken(credentials.access_token);
    await query(
      "update oauth_connections set access_token_encrypted = $1, expires_at = $2, updated_at = now() where id = $3",
      [
        newAccessTokenEnc,
        credentials.expiry_date ? new Date(credentials.expiry_date).toISOString() : null,
        connection.id,
      ]
    );

    oauth2Client.setCredentials({ access_token: credentials.access_token });
    const { data } = await calendar.events.list({
      calendarId: "primary",
      timeMin: new Date().toISOString(),
      maxResults: 10,
      singleEvents: true,
      orderBy: "startTime",
    });
    return NextResponse.json({ events: data.items ?? [] });
  }
}
