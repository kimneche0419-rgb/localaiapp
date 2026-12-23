import { supabaseService } from "@/lib/supabase/server";

/** Stores a secret in Supabase Vault (pgsodium-encrypted) and returns its id. The plaintext is
 * never written to an ordinary table row -- only this opaque id is. */
export async function storeSecret(secret: string, description?: string): Promise<string> {
  const { data, error } = await supabaseService().rpc("vault_store_secret", {
    secret,
    description: description ?? null,
  });
  if (error || !data) {
    throw new Error(`Failed to store secret in vault: ${error?.message}`);
  }
  return data as string;
}

/** Decrypts a secret by id. Call this only immediately before using the credential, after
 * recordAccessBeforeUse() has already written the audit log entry -- never log, persist, or
 * return the result of this function to a client response. */
export async function readSecret(secretId: string): Promise<string> {
  const { data, error } = await supabaseService().rpc("vault_read_secret", {
    secret_id: secretId,
  });
  if (error || !data) {
    throw new Error(`Failed to read secret from vault: ${error?.message}`);
  }
  return data as string;
}
