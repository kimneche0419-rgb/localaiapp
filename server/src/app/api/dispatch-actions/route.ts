import { handleSchedule } from "@vercel/schedules";
import { query } from "@/lib/db";
import { sendPush } from "@/lib/onesignal";

type DueAction = {
  id: string;
  user_id: string;
  prompt: string;
  hour: number;
  minute: number;
  repeat_daily: boolean;
};

/** This is a Vercel Schedules *function target* (see vercel.json's `experimentalTriggers`), not
 * a public route -- only Vercel's own scheduler can invoke it, so unlike a *path* target it
 * neither needs nor receives a CRON_SECRET bearer header (Vercel only sends that to path
 * targets). It's excluded from Clerk's middleware check for the same reason: no user, and no
 * secret-check, is ever involved here. Runs on a 15-minute schedule (see vercel.json) -- "due"
 * means the action's hour:minute falls within the 20 minutes before now in Asia/Seoul time,
 * generous enough to absorb Vercel's own scheduling jitter. */
export const POST = handleSchedule(async () => {
  const { hour: nowHour, minute: nowMinute, dateKey: today } = kstNow();
  const nowMinutes = nowHour * 60 + nowMinute;

  const { rows: candidates } = await query<DueAction>(
    `select id, user_id, prompt, hour, minute, repeat_daily
     from scheduled_actions
     where enabled = true and (last_dispatched_date is null or last_dispatched_date <> $1)`,
    [today]
  );

  const due = candidates.filter((a) => {
    const scheduledMinutes = a.hour * 60 + a.minute;
    const diff = (nowMinutes - scheduledMinutes + 1440) % 1440;
    return diff >= 0 && diff < 20;
  });

  let dispatched = 0;
  for (const action of due) {
    const { rows: devices } = await query<{ onesignal_player_id: string }>(
      "select onesignal_player_id from device_tokens where user_id = $1",
      [action.user_id]
    );
    const playerIds = devices.map((d) => d.onesignal_player_id);

    // Logged before the push attempt, mirroring this project's log-before-use principle for the
    // earlier OAuth design -- here applied to "before sending a push that triggers a real action
    // on the user's device".
    const status = playerIds.length > 0 ? "sent" : "no_device_registered";
    await query(
      "insert into action_dispatch_log (action_id, user_id, status, detail) values ($1, $2, $3, $4)",
      [action.id, action.user_id, status, JSON.stringify({ prompt: action.prompt })]
    );

    if (playerIds.length > 0) {
      await sendPush({
        playerIds,
        title: "예약된 작업",
        body: action.prompt,
        data: { action_id: action.id, prompt: action.prompt },
      });
      dispatched += 1;
    }

    await query(
      `update scheduled_actions set last_dispatched_date = $1, enabled = $2 where id = $3`,
      [today, action.repeat_daily, action.id]
    );
  }

  console.log(`dispatch-actions: checked ${candidates.length}, dispatched ${dispatched}`);
});

function kstNow(): { hour: number; minute: number; dateKey: string } {
  const kst = new Date(new Date().toLocaleString("en-US", { timeZone: "Asia/Seoul" }));
  const pad = (n: number) => String(n).padStart(2, "0");
  return {
    hour: kst.getHours(),
    minute: kst.getMinutes(),
    dateKey: `${kst.getFullYear()}-${pad(kst.getMonth() + 1)}-${pad(kst.getDate())}`,
  };
}
