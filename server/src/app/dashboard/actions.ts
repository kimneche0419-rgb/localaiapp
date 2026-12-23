"use server";

import { auth, currentUser } from "@clerk/nextjs/server";
import { revalidatePath } from "next/cache";
import { ensureUser } from "@/lib/users";
import { createAction, deleteAction } from "@/lib/actions-db";

async function requireDbUserId(): Promise<string> {
  const { userId } = await auth();
  if (!userId) throw new Error("not_signed_in");
  const user = await currentUser();
  const name = user?.firstName ?? user?.username ?? null;
  return ensureUser(userId, name);
}

export async function createActionForm(formData: FormData): Promise<void> {
  const dbUserId = await requireDbUserId();
  const prompt = String(formData.get("prompt") ?? "").trim();
  const hour = Number(formData.get("hour"));
  const minute = Number(formData.get("minute"));
  const repeatDaily = formData.get("repeatDaily") === "on";
  if (!prompt || Number.isNaN(hour) || Number.isNaN(minute)) return;
  await createAction(dbUserId, { prompt, hour, minute, repeatDaily });
  revalidatePath("/dashboard");
}

export async function deleteActionForm(formData: FormData): Promise<void> {
  const dbUserId = await requireDbUserId();
  const actionId = String(formData.get("actionId") ?? "");
  if (!actionId) return;
  await deleteAction(dbUserId, actionId);
  revalidatePath("/dashboard");
}
