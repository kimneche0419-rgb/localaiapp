import { supabaseService } from "@/lib/supabase/server";

/**
 * Writes a record of a credential use to the append-only audit log, synchronously BEFORE the
 * credential is actually used -- mirroring pickle-com/credential-enclave's "a node records a use
 * before the use" principle. Throws (and the caller must not proceed to use the token) if the
 * write itself fails, so a credential is never used without a confirmed log entry first.
 */
export async function recordAccessBeforeUse(params: {
  userId: string;
  connectionId: string;
  action: string;
  detail?: Record<string, unknown>;
}): Promise<void> {
  const { error } = await supabaseService()
    .from("credential_access_log")
    .insert({
      user_id: params.userId,
      connection_id: params.connectionId,
      action: params.action,
      detail: params.detail ?? {},
    });
  if (error) {
    throw new Error(`Failed to write audit log before credential use: ${error.message}`);
  }
}
