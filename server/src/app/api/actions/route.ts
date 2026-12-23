import { NextRequest, NextResponse } from "next/server";
import { auth, currentUser } from "@clerk/nextjs/server";
import { ensureUser } from "@/lib/users";
import { createAction, listActions } from "@/lib/actions-db";

async function requireDbUserId(): Promise<string | null> {
  const { userId } = await auth();
  if (!userId) return null;
  const user = await currentUser();
  return ensureUser(userId, user?.firstName ?? user?.username ?? null);
}

export async function GET() {
  const dbUserId = await requireDbUserId();
  if (!dbUserId) return NextResponse.json({ error: "not_signed_in" }, { status: 401 });
  return NextResponse.json({ actions: await listActions(dbUserId) });
}

export async function POST(req: NextRequest) {
  const dbUserId = await requireDbUserId();
  if (!dbUserId) return NextResponse.json({ error: "not_signed_in" }, { status: 401 });

  const body = (await req.json()) as {
    prompt?: string;
    hour?: number;
    minute?: number;
    repeat_daily?: boolean;
  };
  if (
    !body.prompt ||
    typeof body.hour !== "number" ||
    typeof body.minute !== "number" ||
    body.hour < 0 ||
    body.hour > 23 ||
    body.minute < 0 ||
    body.minute > 59
  ) {
    return NextResponse.json({ error: "invalid_body" }, { status: 400 });
  }

  const action = await createAction(dbUserId, {
    prompt: body.prompt,
    hour: body.hour,
    minute: body.minute,
    repeatDaily: body.repeat_daily ?? true,
  });
  return NextResponse.json({ action });
}
