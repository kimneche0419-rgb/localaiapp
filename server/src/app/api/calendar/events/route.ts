import { NextResponse } from "next/server";
import { google } from "googleapis";
import { googleOAuthClient } from "@/lib/google-oauth";
import { supabaseForUser, supabaseService } from "@/lib/supabase/server";
import { readSecret, storeSecret } from "@/lib/vault";
import { recordAccessBeforeUse } from "@/lib/audit";

/** Example of the whole chain end to end: authenticate the caller, find their stored connection,
 * log the intent to use it, THEN decrypt and use the token, refreshing and re-storing it if
 * expired. This is the one pattern every future provider/action route should copy. */
export async function GET() {
  const supabase = await supabaseForUser();
  const {
    data: { user },
  } = await supabase.auth.getUser();
  if (!user) {
    return NextResponse.json({ error: "not_signed_in" }, { status: 401 });
  }

  const { data: connection, error: connError } = await supabaseService()
    .from("oauth_connections")
    .select("*")
    .eq("user_id", user.id)
    .eq("provider", "google")
    .maybeSingle();
  if (connError || !connection) {
    return NextResponse.json({ error: "google_not_connected" }, { status: 404 });
  }

  // Audit log write happens before any token is read or used, and the request is aborted if it
  // fails -- see recordAccessBeforeUse's doc comment.
  await recordAccessBeforeUse({
    userId: user.id,
    connectionId: connection.id,
    action: "calendar.events.list",
  });

  const accessToken = await readSecret(connection.access_token_secret_id);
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
    if (status !== 401 || !connection.refresh_token_secret_id) {
      return NextResponse.json({ error: "calendar_fetch_failed" }, { status: 502 });
    }

    // Access token expired: refresh it, store the new one, and retry once. Still logged before
    // use above; this just extends that same already-recorded access.
    const refreshToken = await readSecret(connection.refresh_token_secret_id);
    oauth2Client.setCredentials({ refresh_token: refreshToken });
    const { credentials } = await oauth2Client.refreshAccessToken();
    if (!credentials.access_token) {
      return NextResponse.json({ error: "token_refresh_failed" }, { status: 502 });
    }
    const newAccessTokenSecretId = await storeSecret(
      credentials.access_token,
      `google access token for ${user.id} (refreshed)`
    );
    await supabaseService()
      .from("oauth_connections")
      .update({
        access_token_secret_id: newAccessTokenSecretId,
        expires_at: credentials.expiry_date ? new Date(credentials.expiry_date).toISOString() : null,
        updated_at: new Date().toISOString(),
      })
      .eq("id", connection.id);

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
