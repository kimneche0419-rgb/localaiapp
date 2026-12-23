import { NextRequest, NextResponse } from "next/server";
import { cookies } from "next/headers";
import { exchangeKakaoCode, fetchKakaoUser, KAKAO_SCOPES } from "@/lib/kakao-oauth";
import { query } from "@/lib/db";
import { encryptToken } from "@/lib/crypto";
import { createSession, SESSION_COOKIE } from "@/lib/session";

export async function GET(req: NextRequest) {
  const url = new URL(req.url);
  const code = url.searchParams.get("code");
  const state = url.searchParams.get("state");
  const cookieStore = await cookies();
  const expectedState = cookieStore.get("kakao_oauth_state")?.value;
  cookieStore.delete("kakao_oauth_state");

  if (!code || !state || !expectedState || state !== expectedState) {
    return NextResponse.json({ error: "invalid_state" }, { status: 400 });
  }

  const tokens = await exchangeKakaoCode(code);

  // The Kakao user id identifies who signed in -- this doubles as login, no separate password/
  // magic-link system needed.
  const kakaoUser = await fetchKakaoUser(tokens.access_token);
  const nickname = kakaoUser.kakao_account?.profile?.nickname ?? null;

  const { rows: userRows } = await query<{ id: string }>(
    `insert into users (kakao_id, name)
     values ($1, $2)
     on conflict (kakao_id) do update set name = excluded.name
     returning id`,
    [String(kakaoUser.id), nickname]
  );
  const userId = userRows[0].id;

  // Plaintext tokens exist only in this function's local variables, from here to the
  // encryptToken calls below -- never written to a log, never returned in a response body.
  const accessTokenEnc = await encryptToken(tokens.access_token);
  const refreshTokenEnc = tokens.refresh_token ? await encryptToken(tokens.refresh_token) : null;
  const expiresAt = new Date(Date.now() + tokens.expires_in * 1000).toISOString();

  const { rows: connRows } = await query<{ id: string }>(
    `insert into oauth_connections (user_id, provider, scopes, access_token_encrypted, refresh_token_encrypted, expires_at)
     values ($1, 'kakao', $2, $3, $4, $5)
     on conflict (user_id, provider) do update set
       scopes = excluded.scopes,
       access_token_encrypted = excluded.access_token_encrypted,
       refresh_token_encrypted = coalesce(excluded.refresh_token_encrypted, oauth_connections.refresh_token_encrypted),
       expires_at = excluded.expires_at,
       updated_at = now()
     returning id`,
    [userId, KAKAO_SCOPES, accessTokenEnc, refreshTokenEnc, expiresAt]
  );

  await query(
    "insert into credential_access_log (user_id, connection_id, action, detail) values ($1, $2, $3, $4)",
    [userId, connRows[0].id, "kakao.oauth.connected", JSON.stringify({ scopes: KAKAO_SCOPES })]
  );

  const sessionToken = await createSession(userId);
  const res = NextResponse.redirect(new URL("/connect/kakao?connected=1", process.env.APP_URL));
  res.cookies.set(SESSION_COOKIE, sessionToken, {
    httpOnly: true,
    secure: true,
    sameSite: "lax",
    maxAge: 60 * 60 * 24 * 30,
    path: "/",
  });
  return res;
}
