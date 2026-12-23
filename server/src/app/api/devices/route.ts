import { NextRequest, NextResponse } from "next/server";
import { auth, currentUser } from "@clerk/nextjs/server";
import { ensureUser } from "@/lib/users";
import { registerDevice } from "@/lib/actions-db";

/** The Android app calls this once it has both a Clerk session token and a OneSignal player id,
 * so the server knows which device to push scheduled actions to. */
export async function POST(req: NextRequest) {
  const { userId } = await auth();
  if (!userId) return NextResponse.json({ error: "not_signed_in" }, { status: 401 });

  const body = (await req.json()) as { onesignal_player_id?: string };
  if (!body.onesignal_player_id) {
    return NextResponse.json({ error: "missing_onesignal_player_id" }, { status: 400 });
  }

  const user = await currentUser();
  const dbUserId = await ensureUser(userId, user?.firstName ?? user?.username ?? null);
  await registerDevice(dbUserId, body.onesignal_player_id);
  return NextResponse.json({ ok: true });
}
