import { query } from "@/lib/db";

export type ScheduledAction = {
  id: string;
  prompt: string;
  hour: number;
  minute: number;
  repeat_daily: boolean;
  enabled: boolean;
  created_at: string;
};

export async function listActions(userId: string): Promise<ScheduledAction[]> {
  const { rows } = await query<ScheduledAction>(
    "select id, prompt, hour, minute, repeat_daily, enabled, created_at from scheduled_actions where user_id = $1 order by created_at desc",
    [userId]
  );
  return rows;
}

export async function createAction(
  userId: string,
  params: { prompt: string; hour: number; minute: number; repeatDaily: boolean }
): Promise<ScheduledAction> {
  const { rows } = await query<ScheduledAction>(
    `insert into scheduled_actions (user_id, prompt, hour, minute, repeat_daily)
     values ($1, $2, $3, $4, $5)
     returning id, prompt, hour, minute, repeat_daily, enabled, created_at`,
    [userId, params.prompt, params.hour, params.minute, params.repeatDaily]
  );
  return rows[0];
}

export async function deleteAction(userId: string, actionId: string): Promise<void> {
  await query("delete from scheduled_actions where id = $1 and user_id = $2", [actionId, userId]);
}

export type DispatchLogRow = { action_id: string; status: string; dispatched_at: string };

export async function listDispatchLog(userId: string, limit = 10): Promise<DispatchLogRow[]> {
  const { rows } = await query<DispatchLogRow>(
    "select action_id, status, dispatched_at from action_dispatch_log where user_id = $1 order by dispatched_at desc limit $2",
    [userId, limit]
  );
  return rows;
}

export async function registerDevice(userId: string, playerId: string): Promise<void> {
  await query(
    `insert into device_tokens (user_id, onesignal_player_id)
     values ($1, $2)
     on conflict (user_id, onesignal_player_id) do nothing`,
    [userId, playerId]
  );
}

export async function listDeviceCount(userId: string): Promise<number> {
  const { rows } = await query<{ count: string }>(
    "select count(*) from device_tokens where user_id = $1",
    [userId]
  );
  return Number(rows[0].count);
}
