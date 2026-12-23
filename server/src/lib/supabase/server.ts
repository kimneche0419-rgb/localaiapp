import { createServerClient } from "@supabase/ssr";
import { createClient, SupabaseClient } from "@supabase/supabase-js";
import { cookies } from "next/headers";

/**
 * Per-request client bound to the signed-in user's session (if any), used for reads that must
 * respect Row Level Security -- e.g. a user listing their own connections or audit log. This
 * client has NO special privileges: it can only see what RLS policies let `authenticated` see.
 */
export async function supabaseForUser() {
  const cookieStore = await cookies();
  return createServerClient(
    process.env.NEXT_PUBLIC_SUPABASE_URL!,
    process.env.NEXT_PUBLIC_SUPABASE_ANON_KEY!,
    {
      cookies: {
        getAll() {
          return cookieStore.getAll();
        },
        setAll(cookiesToSet) {
          try {
            cookiesToSet.forEach(({ name, value, options }) =>
              cookieStore.set(name, value, options)
            );
          } catch {
            // Called from a Server Component render where cookies can't be mutated; the
            // middleware (if present) refreshes the session instead. Safe to ignore here.
          }
        },
      },
    }
  );
}

/**
 * Service-role client: bypasses Row Level Security entirely. This is the ONLY client allowed to
 * write oauth_connections / credential_access_log rows, or call vault_store_secret /
 * vault_read_secret. Never import this into client-side code or send its key to a browser --
 * SUPABASE_SERVICE_ROLE_KEY must only ever be an untouched server-side env var.
 */
let serviceClient: SupabaseClient | null = null;
export function supabaseService(): SupabaseClient {
  if (!serviceClient) {
    serviceClient = createClient(
      process.env.NEXT_PUBLIC_SUPABASE_URL!,
      process.env.SUPABASE_SERVICE_ROLE_KEY!,
      { auth: { persistSession: false } }
    );
  }
  return serviceClient;
}
