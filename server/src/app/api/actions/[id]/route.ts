import { NextRequest, NextResponse } from "next/server";
import { auth, currentUser } from "@clerk/nextjs/server";
import { ensureUser } from "@/lib/users";
import { deleteAction } from "@/lib/actions-db";

export async function DELETE(_req: NextRequest, { params }: { params: Promise<{ id: string }> }) {
  const { userId } = await auth();
  if (!userId) return NextResponse.json({ error: "not_signed_in" }, { status: 401 });
  const user = await currentUser();
  const dbUserId = await ensureUser(userId, user?.firstName ?? user?.username ?? null);

  const { id } = await params;
  await deleteAction(dbUserId, id);
  return NextResponse.json({ ok: true });
}
