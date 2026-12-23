import { query } from "@/lib/db";

/** Our DB's own `users.id` (uuid) for a Clerk-authenticated request, creating the row on first
 * sight. Clerk owns the actual account/credential; this table only ever stores a foreign
 * reference to it (`clerk_user_id`) plus display data, never anything secret. */
export async function ensureUser(clerkUserId: string, name: string | null): Promise<string> {
  const { rows } = await query<{ id: string }>(
    `insert into users (clerk_user_id, name)
     values ($1, $2)
     on conflict (clerk_user_id) do update set name = excluded.name
     returning id`,
    [clerkUserId, name]
  );
  return rows[0].id;
}
