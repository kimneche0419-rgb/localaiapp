import { UserButton } from "@clerk/nextjs";
import { currentUser } from "@clerk/nextjs/server";
import { ensureUser } from "@/lib/users";
import { listActions, listDispatchLog, listDeviceCount } from "@/lib/actions-db";
import { createActionForm, deleteActionForm } from "./actions";

export default async function DashboardPage() {
  const user = await currentUser();
  if (!user) return null; // middleware already guarantees a session here
  const dbUserId = await ensureUser(user.id, user.firstName ?? user.username ?? null);

  const [actionList, dispatchLog, deviceCount] = await Promise.all([
    listActions(dbUserId),
    listDispatchLog(dbUserId),
    listDeviceCount(dbUserId),
  ]);

  return (
    <main style={{ padding: 32, maxWidth: 640 }}>
      <div style={{ display: "flex", justifyContent: "space-between", alignItems: "center" }}>
        <h1>{user.firstName ?? user.username ?? "사용자"}님의 예약 작업</h1>
        <UserButton />
      </div>

      <p>
        {deviceCount > 0
          ? `✅ 연결된 폰 ${deviceCount}대`
          : "⚠️ 아직 연결된 폰이 없어요. AiChat 앱에서 이 계정으로 로그인하면 여기서 만든 예약이 폰에 푸시로 전달돼요."}
      </p>

      <h2>새 예약 작업 추가</h2>
      <form action={createActionForm} style={{ display: "flex", flexDirection: "column", gap: 8, maxWidth: 360 }}>
        <input type="text" name="prompt" placeholder="예: 오늘 날씨 알려줘" required style={{ padding: 8 }} />
        <div style={{ display: "flex", gap: 8 }}>
          <input type="number" name="hour" placeholder="시 (0-23)" min={0} max={23} required style={{ padding: 8, width: 100 }} />
          <input type="number" name="minute" placeholder="분 (0-59)" min={0} max={59} required style={{ padding: 8, width: 100 }} />
        </div>
        <label><input type="checkbox" name="repeatDaily" defaultChecked /> 매일 반복</label>
        <button type="submit" style={{ padding: "8px 16px" }}>추가</button>
      </form>

      <h2>예약 목록</h2>
      <ul>
        {actionList.map((a) => (
          <li key={a.id} style={{ marginBottom: 8 }}>
            {String(a.hour).padStart(2, "0")}:{String(a.minute).padStart(2, "0")}
            {a.repeat_daily ? " (매일)" : " (1회)"} — {a.prompt}
            {!a.enabled && " (완료됨)"}
            <form action={deleteActionForm} style={{ display: "inline" }}>
              <input type="hidden" name="actionId" value={a.id} />
              <button type="submit" style={{ marginLeft: 8 }}>삭제</button>
            </form>
          </li>
        ))}
      </ul>

      <h2>발송 기록 (최근 10건)</h2>
      <p>서버가 폰으로 푸시를 보낸 기록 — 보내기 *전*에 먼저 남도록 설계됨.</p>
      <ul>
        {dispatchLog.map((row, i) => (
          <li key={i}>{row.status} — {new Date(row.dispatched_at).toLocaleString("ko-KR")}</li>
        ))}
      </ul>
    </main>
  );
}
