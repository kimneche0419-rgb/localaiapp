import { NextResponse } from "next/server";
import { randomBytes } from "crypto";
import { cookies } from "next/headers";
import { kakaoAuthorizeUrl } from "@/lib/kakao-oauth";

/** Starts the combined "sign in + connect Kakao Talk Calendar" flow -- there's no separate login
 * step before this one; signing in with Kakao *is* how an account is created/recognized here. */
export async function GET() {
  // CSRF/state binding: a random value stored in an httpOnly cookie, checked again in the
  // callback. Without this, an attacker could trick a signed-in user into completing someone
  // else's OAuth flow (an open-redirect-style account-linking attack).
  const state = randomBytes(24).toString("hex");
  (await cookies()).set("kakao_oauth_state", state, {
    httpOnly: true,
    secure: true,
    sameSite: "lax",
    maxAge: 600,
    path: "/",
  });
  return NextResponse.redirect(kakaoAuthorizeUrl(state));
}
