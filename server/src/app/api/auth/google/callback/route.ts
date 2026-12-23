import { NextRequest, NextResponse } from "next/server";
import { cookies } from "next/headers";
import { googleOAuthClient, GOOGLE_SCOPES } from "@/lib/google-oauth";
import { supabaseForUser, supabaseService } from "@/lib/supabase/server";
import { storeSecret } from "@/lib/vault";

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

  const supabase = await supabaseForUser();
  const {
    data: { user },
  } = await supabase.auth.getUser();
  if (!user) {
    return NextResponse.redirect(new URL("/login", process.env.APP_URL));
  }

  const oauth2Client = googleOAuthClient();
  const { tokens } = await oauth2Client.getToken(code);
  if (!tokens.access_token) {
    return NextResponse.json({ error: "token_exchange_failed" }, { status: 502 });
  }

  // Plaintext tokens exist only in this function's local variables, from here to the vault
  // calls below -- never written to a log, never put in a table column, never returned in a
  // response body.
  const accessTokenSecretId = await storeSecret(tokens.access_token, `google access token for ${user.id}`);
  const refreshTokenSecretId = tokens.refresh_token
    ? await storeSecret(tokens.refresh_token, `google refresh token for ${user.id}`)
    : null;

  const expiresAt = tokens.expiry_date ? new Date(tokens.expiry_date).toISOString() : null;

  const { error } = await supabaseService().from("oauth_connections").upsert(
    {
      user_id: user.id,
      provider: "google",
      scopes: GOOGLE_SCOPES,
      access_token_secret_id: accessTokenSecretId,
      refresh_token_secret_id: refreshTokenSecretId,
      expires_at: expiresAt,
      updated_at: new Date().toISOString(),
    },
    { onConflict: "user_id,provider" }
  );
  if (error) {
    return NextResponse.json({ error: error.message }, { status: 500 });
  }

  return NextResponse.redirect(new URL("/connect/google?connected=1", process.env.APP_URL));
}
