import { NextResponse } from "next/server";
import { randomBytes } from "crypto";
import { cookies } from "next/headers";
import { googleOAuthClient, GOOGLE_SCOPES } from "@/lib/google-oauth";
import { supabaseForUser } from "@/lib/supabase/server";

/** Starts the "connect Google Calendar" flow. Requires the user to already be signed in to this
 * app (via Supabase Auth, e.g. email/magic-link) -- this is a *second*, separate OAuth grant on
 * top of that, specifically for Calendar access, not a login mechanism itself. */
export async function GET() {
  const supabase = await supabaseForUser();
  const {
    data: { user },
  } = await supabase.auth.getUser();
  if (!user) {
    return NextResponse.redirect(new URL("/login?next=/connect/google", process.env.APP_URL));
  }

  // CSRF/state binding: a random value stored in an httpOnly cookie, checked again in the
  // callback. Without this, an attacker could trick a signed-in user into completing someone
  // else's OAuth flow (an open-redirect-style account-linking attack).
  const state = randomBytes(24).toString("hex");
  (await cookies()).set("google_oauth_state", state, {
    httpOnly: true,
    secure: true,
    sameSite: "lax",
    maxAge: 600,
    path: "/",
  });

  const url = googleOAuthClient().generateAuthUrl({
    access_type: "offline", // required to receive a refresh_token
    prompt: "consent",      // forces a refresh_token on every connect, not just the first ever
    scope: GOOGLE_SCOPES,
    state,
  });
  return NextResponse.redirect(url);
}
