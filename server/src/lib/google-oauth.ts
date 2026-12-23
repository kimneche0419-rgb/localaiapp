import { google } from "googleapis";

/** The only scope this starter wires up end-to-end: read-only Calendar access. Add more scopes
 * here (and a matching API route) only once each one has a real, reviewed use -- Google's OAuth
 * consent screen (and its verification review, required once you request more than a few basic
 * scopes) is scoped per-app, not per-request, so every scope here is a standing grant every
 * connected user sees and re-consents to. */
export const GOOGLE_SCOPES = ["https://www.googleapis.com/auth/calendar.readonly"];

export function googleOAuthClient() {
  return new google.auth.OAuth2(
    process.env.GOOGLE_CLIENT_ID,
    process.env.GOOGLE_CLIENT_SECRET,
    process.env.GOOGLE_REDIRECT_URI
  );
}
