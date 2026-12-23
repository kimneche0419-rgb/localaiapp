import { query } from "@/lib/db";

function requireKey(): string {
  const key = process.env.TOKEN_ENCRYPTION_KEY;
  if (!key) throw new Error("TOKEN_ENCRYPTION_KEY is not set");
  return key;
}

/** Encrypts a plaintext OAuth token with pgcrypto (pgp_sym_encrypt), keyed by
 * TOKEN_ENCRYPTION_KEY. The plaintext never touches an ordinary table column -- only the
 * returned ciphertext (a bytea) does. */
export async function encryptToken(plaintext: string): Promise<Buffer> {
  const { rows } = await query<{ enc: Buffer }>(
    "select pgp_sym_encrypt($1, $2) as enc",
    [plaintext, requireKey()]
  );
  return rows[0].enc;
}

/** Decrypts a stored token. Call this only immediately before using the credential, after
 * recordAccessBeforeUse() has already written the audit log entry -- never log, persist, or
 * return the result of this function in a client response. */
export async function decryptToken(ciphertext: Buffer): Promise<string> {
  const { rows } = await query<{ dec: string }>(
    "select pgp_sym_decrypt($1, $2) as dec",
    [ciphertext, requireKey()]
  );
  return rows[0].dec;
}
