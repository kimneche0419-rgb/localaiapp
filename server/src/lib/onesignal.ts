/** Sends a push notification through OneSignal's REST API. Chosen over raw Firebase Cloud
 * Messaging because OneSignal can deliver Android push through its own shared Firebase project
 * -- the developer never needs a Firebase/Google Cloud project of their own for this. */
export async function sendPush(params: {
  playerIds: string[];
  title: string;
  body: string;
  data?: Record<string, unknown>;
}): Promise<void> {
  const appId = process.env.ONESIGNAL_APP_ID;
  const apiKey = process.env.ONESIGNAL_REST_API_KEY;
  if (!appId || !apiKey) throw new Error("ONESIGNAL_APP_ID/ONESIGNAL_REST_API_KEY not set");
  if (params.playerIds.length === 0) return;

  const res = await fetch("https://onesignal.com/api/v1/notifications", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      Authorization: `Basic ${apiKey}`,
    },
    body: JSON.stringify({
      app_id: appId,
      include_player_ids: params.playerIds,
      headings: { en: params.title, ko: params.title },
      contents: { en: params.body, ko: params.body },
      data: params.data ?? {},
    }),
  });
  if (!res.ok) {
    throw new Error(`OneSignal push failed: ${res.status} ${await res.text()}`);
  }
}
