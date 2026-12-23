import { google } from "googleapis";

/** Login and the Calendar connection happen in one combined OAuth flow (no separate magic-link
 * or password system) -- the "openid"/userinfo scopes identify the signed-in user, the Calendar
 * scope is the one real data grant. Add more scopes here (and a matching API route) only once
 * each one has a real, reviewed use -- Google's OAuth consent screen (and its verification
 * review, required once you request more than a few basic scopes) is scoped per-app, not
 * per-request, so every scope here is a standing grant every connected user sees and re-consents
 * to. */
export const LOGIN_SCOPES = [
  "openid",
  "https://www.googleapis.com/auth/userinfo.email",
  "https://www.googleapis.com/auth/userinfo.profile",
];
export const CALENDAR_SCOPES = ["https://www.googleapis.com/auth/calendar.readonly"];
export const GOOGLE_SCOPES = [...LOGIN_SCOPES, ...CALENDAR_SCOPES];

export function googleOAuthClient() {
  return new google.auth.OAuth2(
    process.env.GOOGLE_CLIENT_ID,
    process.env.GOOGLE_CLIENT_SECRET,
    process.env.GOOGLE_REDIRECT_URI
  );
}
