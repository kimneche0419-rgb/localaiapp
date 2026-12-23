const KAKAO_AUTH_BASE = "https://kauth.kakao.com";
const KAKAO_API_BASE = "https://kapi.kakao.com";

/** The one scope this starter wires up end-to-end: Talk Calendar read/write. In a brand-new
 * Kakao app this only works for the app owner and registered test members until Kakao's own
 * business-info review approves it for everyone else -- same shape as Google's "Testing mode"
 * cap. Add more scopes here (and a matching API route) only once each one has a real, reviewed
 * use. */
export const KAKAO_SCOPES = ["talk_calendar"];

function requireEnv(name: string): string {
  const value = process.env[name];
  if (!value) throw new Error(`${name} is not set`);
  return value;
}

export function kakaoAuthorizeUrl(state: string): string {
  const params = new URLSearchParams({
    client_id: requireEnv("KAKAO_REST_API_KEY"),
    redirect_uri: requireEnv("KAKAO_REDIRECT_URI"),
    response_type: "code",
    scope: KAKAO_SCOPES.join(" "),
    state,
  });
  return `${KAKAO_AUTH_BASE}/oauth/authorize?${params.toString()}`;
}

export type KakaoTokens = {
  access_token: string;
  refresh_token?: string;
  expires_in: number;
};

async function kakaoTokenRequest(body: Record<string, string>): Promise<KakaoTokens> {
  const params = new URLSearchParams({
    client_id: requireEnv("KAKAO_REST_API_KEY"),
    ...body,
  });
  // Client Secret is optional in Kakao's console (a per-app toggle); only send it if configured.
  if (process.env.KAKAO_CLIENT_SECRET) {
    params.set("client_secret", process.env.KAKAO_CLIENT_SECRET);
  }
  const res = await fetch(`${KAKAO_AUTH_BASE}/oauth/token`, {
    method: "POST",
    headers: { "Content-Type": "application/x-www-form-urlencoded" },
    body: params.toString(),
  });
  if (!res.ok) {
    throw new Error(`Kakao token request failed: ${res.status} ${await res.text()}`);
  }
  return (await res.json()) as KakaoTokens;
}

export function exchangeKakaoCode(code: string): Promise<KakaoTokens> {
  return kakaoTokenRequest({
    grant_type: "authorization_code",
    redirect_uri: requireEnv("KAKAO_REDIRECT_URI"),
    code,
  });
}

export function refreshKakaoToken(refreshToken: string): Promise<KakaoTokens> {
  return kakaoTokenRequest({ grant_type: "refresh_token", refresh_token: refreshToken });
}

export type KakaoUser = {
  id: number;
  kakao_account?: { profile?: { nickname?: string } };
};

/** `id` is always returned on any successful login with no extra consent needed -- used as the
 * stable account identifier instead of requiring an email-consent item. */
export async function fetchKakaoUser(accessToken: string): Promise<KakaoUser> {
  const res = await fetch(`${KAKAO_API_BASE}/v2/user/me`, {
    headers: { Authorization: `Bearer ${accessToken}` },
  });
  if (!res.ok) {
    throw new Error(`Kakao user info request failed: ${res.status} ${await res.text()}`);
  }
  return (await res.json()) as KakaoUser;
}

export type KakaoCalendarEvent = {
  id: string;
  title?: string;
  time?: { start_at?: string; end_at?: string; all_day?: boolean };
};

export class KakaoApiError extends Error {
  status: number;
  constructor(status: number, message: string) {
    super(message);
    this.status = status;
  }
}

export async function listKakaoCalendarEvents(accessToken: string): Promise<KakaoCalendarEvent[]> {
  const from = new Date();
  const to = new Date(from.getTime() + 30 * 24 * 60 * 60 * 1000);
  const params = new URLSearchParams({
    calendar_id: "primary",
    from: from.toISOString().replace(/\.\d{3}Z$/, "Z"),
    to: to.toISOString().replace(/\.\d{3}Z$/, "Z"),
  });
  const res = await fetch(`${KAKAO_API_BASE}/v2/api/calendar/events?${params.toString()}`, {
    headers: { Authorization: `Bearer ${accessToken}` },
  });
  if (!res.ok) {
    throw new KakaoApiError(res.status, await res.text());
  }
  const data = (await res.json()) as { events?: KakaoCalendarEvent[] };
  return data.events ?? [];
}
