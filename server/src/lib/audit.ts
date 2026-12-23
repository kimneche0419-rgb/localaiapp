import { query } from "@/lib/db";

/**
 * Writes a record of a credential use to the append-only audit log, synchronously BEFORE the
 * credential is actually used -- mirroring pickle-com/credential-enclave's "a node records a use
 * before the use" principle. If the insert itself throws, it propagates here and the caller must
 * not proceed to use the token, so a credential is never used without a confirmed log entry
 * first.
 */
export async function recordAccessBeforeUse(params: {
  userId: string;
  connectionId: string;
  action: string;
  detail?: Record<string, unknown>;
}): Promise<void> {
  await query(
    "insert into credential_access_log (user_id, connection_id, action, detail) values ($1, $2, $3, $4)",
    [params.userId, params.connectionId, params.action, JSON.stringify(params.detail ?? {})]
  );
}
