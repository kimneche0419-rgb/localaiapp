import { NextRequest, NextResponse } from "next/server";
import { cookies } from "next/headers";
import { googleOAuthClient, GOOGLE_SCOPES } from "@/lib/google-oauth";
import { query } from "@/lib/db";
import { encryptToken } from "@/lib/crypto";
import { createSession, SESSION_COOKIE } from "@/lib/session";

export async function GET(req: NextRequest) {
  const url = new URL(req.url);
  const code = url.searchParams.get("code");
  const state = url.searchParams.get("state");
  const cookieStore = await cookies();
  const expectedState = cookieStore.get("google_oauth_state")?.value;
  cookieStore.delete("google_oauth_state");

  if (!code || !state || !expectedState || state !== expectedState) {
    return NextResponse.json({ error: "invalid_state" }, { status: 400 });
  }

  const oauth2Client = googleOAuthClient();
  const { tokens } = await oauth2Client.getToken(code);
  if (!tokens.access_token || !tokens.id_token) {
    return NextResponse.json({ error: "token_exchange_failed" }, { status: 502 });
  }

  // The id_token identifies who signed in -- this doubles as login, no separate password/
  // magic-link system needed.
  const ticket = await oauth2Client.verifyIdToken({
    idToken: tokens.id_token,
    audience: process.env.GOOGLE_CLIENT_ID,
  });
  const payload = ticket.getPayload();
  if (!payload?.sub || !payload.email) {
    return NextResponse.json({ error: "no_identity" }, { status: 502 });
  }

  const { rows: userRows } = await query<{ id: string }>(
    `insert into users (google_sub, email, name, picture)
     values ($1, $2, $3, $4)
     on conflict (google_sub) do update set email = excluded.email, name = excluded.name, picture = excluded.picture
     returning id`,
    [payload.sub, payload.email, payload.name ?? null, payload.picture ?? null]
  );
  const userId = userRows[0].id;

  // Plaintext tokens exist only in this function's local variables, from here to the
  // encryptToken calls below -- never written to a log, never returned in a response body.
  const accessTokenEnc = await encryptToken(tokens.access_token);
  const refreshTokenEnc = tokens.refresh_token ? await encryptToken(tokens.refresh_token) : null;
  const expiresAt = tokens.expiry_date ? new Date(tokens.expiry_date).toISOString() : null;

  const { rows: connRows } = await query<{ id: string }>(
    `insert into oauth_connections (user_id, provider, scopes, access_token_encrypted, refresh_token_encrypted, expires_at)
     values ($1, 'google', $2, $3, $4, $5)
     on conflict (user_id, provider) do update set
       scopes = excluded.scopes,
       access_token_encrypted = excluded.access_token_encrypted,
       refresh_token_encrypted = coalesce(excluded.refresh_token_encrypted, oauth_connections.refresh_token_encrypted),
       expires_at = excluded.expires_at,
       updated_at = now()
     returning id`,
    [userId, GOOGLE_SCOPES, accessTokenEnc, refreshTokenEnc, expiresAt]
  );

  await query(
    "insert into credential_access_log (user_id, connection_id, action, detail) values ($1, $2, $3, $4)",
    [userId, connRows[0].id, "google.oauth.connected", JSON.stringify({ scopes: GOOGLE_SCOPES })]
  );

  const sessionToken = await createSession(userId);
  const res = NextResponse.redirect(new URL("/connect/google?connected=1", process.env.APP_URL));
  res.cookies.set(SESSION_COOKIE, sessionToken, {
    httpOnly: true,
    secure: true,
    sameSite: "lax",
    maxAge: 60 * 60 * 24 * 30,
    path: "/",
  });
  return res;
}
