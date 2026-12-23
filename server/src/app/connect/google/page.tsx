import { redirect } from "next/navigation";
import { cookies } from "next/headers";
import { supabaseForUser } from "@/lib/supabase/server";

type CalendarEvent = { id: string; summary?: string; start?: { dateTime?: string; date?: string } };

export default async function ConnectGooglePage() {
  const supabase = await supabaseForUser();
  const {
    data: { user },
  } = await supabase.auth.getUser();
  if (!user) redirect("/login?next=/connect/google");

  const { data: connection } = await supabase
    .from("oauth_connections")
    .select("id, scopes, expires_at, created_at")
    .eq("provider", "google")
    .maybeSingle();

  const { data: accessLog } = await supabase
    .from("credential_access_log")
    .select("action, created_at")
    .order("created_at", { ascending: false })
    .limit(10);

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
      <h1>Google 캘린더 연결</h1>
      {!connection ? (
        <a href="/api/auth/google/start">
          <button style={{ padding: "8px 16px" }}>Google 캘린더 연결하기</button>
        </a>
      ) : (
        <>
          <p>✅ 연결됨 ({connection.scopes.join(", ")})</p>
          <h2>다가오는 일정</h2>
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
        {(accessLog ?? []).map((row, i) => (
          <li key={i}>{row.action} — {new Date(row.created_at).toLocaleString("ko-KR")}</li>
        ))}
      </ul>
    </main>
  );
}
