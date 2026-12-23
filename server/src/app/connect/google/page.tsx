import { redirect } from "next/navigation";
import { cookies } from "next/headers";
import { getSessionUser } from "@/lib/session";
import { query } from "@/lib/db";

type CalendarEvent = { id: string; summary?: string; start?: { dateTime?: string; date?: string } };
type AccessLogRow = { action: string; created_at: string };
type ConnectionRow = { id: string; scopes: string[]; expires_at: string | null; created_at: string };

export default async function ConnectGooglePage() {
  const user = await getSessionUser();
  if (!user) redirect("/login");

  const { rows: connRows } = await query<ConnectionRow>(
    "select id, scopes, expires_at, created_at from oauth_connections where user_id = $1 and provider = 'google'",
    [user.id]
  );
  const connection = connRows[0];

  const { rows: accessLog } = await query<AccessLogRow>(
    "select action, created_at from credential_access_log where user_id = $1 order by created_at desc limit 10",
    [user.id]
  );

  let events: CalendarEvent[] = [];
  if (connection) {
    const res = await fetch(`${process.env.APP_URL}/api/calendar/events`, {
      headers: { cookie: (await cookies()).toString() },
      cache: "no-store",
    }).catch(() => null);
    if (res?.ok) {
      const body = (await res.json()) as { events?: CalendarEvent[] };
      events = body.events ?? [];
    }
  }

  return (
    <main style={{ padding: 32, maxWidth: 640 }}>
      <h1>{user.name ?? user.email}님 환영합니다</h1>
      <h2>Google 캘린더 연결</h2>
      {!connection ? (
        <a href="/api/auth/google/start">
          <button style={{ padding: "8px 16px" }}>Google 캘린더 연결하기</button>
        </a>
      ) : (
        <>
          <p>✅ 연결됨 ({connection.scopes.join(", ")})</p>
          <h3>다가오는 일정</h3>
          <ul>
            {events.map((e) => (
              <li key={e.id}>{e.summary ?? "(제목 없음)"} — {e.start?.dateTime ?? e.start?.date}</li>
            ))}
          </ul>
        </>
      )}

      <h2>접근 기록 (최근 10건)</h2>
      <p>이 서버가 내 자격증명을 실제로 사용한 모든 기록 — 사용하기 *전*에 먼저 남도록 설계됨.</p>
      <ul>
        {accessLog.map((row, i) => (
          <li key={i}>{row.action} — {new Date(row.created_at).toLocaleString("ko-KR")}</li>
        ))}
      </ul>
      <form action="/api/auth/logout" method="post" style={{ marginTop: 24 }}>
        <button type="submit">로그아웃</button>
      </form>
    </main>
  );
}
