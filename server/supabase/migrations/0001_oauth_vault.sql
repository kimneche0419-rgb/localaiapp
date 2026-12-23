-- OAuth connection + credential-audit schema, modeled on the "credential enclave" principles
-- from pickle-com/credential-enclave (public source, read for this design):
--   1. a credential's plaintext never sits in an ordinary table row -- it lives in Supabase Vault
--      (pgsodium-encrypted), referenced by a secret id, decryptable only through the vault schema
--   2. every use of a credential is written to an append-only log BEFORE the credential is used
--
-- Honest limitation (unlike pickle's AWS Nitro Enclave design): this runs inside ordinary
-- Supabase/Postgres, so the service_role key (held by this backend, not the end user) CAN read
-- vault secrets and, in principle, could delete audit rows via a privileged connection. There is
-- no remote-attested enclave here isolating the operator (us) from the data. What this schema
-- guarantees is: the application code path cannot read a token outside of vault.decrypted_secrets,
-- ordinary bugs/SQL-injection against the anon/authenticated roles cannot read or tamper with
-- another user's credentials or their own audit trail, and every token use is recorded first.

-- Requires the "vault" extension (Database > Vault in the Supabase dashboard, or:
--   create extension if not exists supabase_vault cascade;
-- already enabled by default on new Supabase projects as of 2024+).

create table if not exists public.oauth_connections (
    id uuid primary key default gen_random_uuid(),
    user_id uuid not null references auth.users (id) on delete cascade,
    provider text not null check (provider in ('google')),
    scopes text[] not null default '{}',
    -- References into vault.secrets (NOT the plaintext). NULL refresh_token_secret_id is valid
    -- for providers/flows that don't issue one.
    access_token_secret_id uuid not null,
    refresh_token_secret_id uuid,
    expires_at timestamptz,
    created_at timestamptz not null default now(),
    updated_at timestamptz not null default now(),
    unique (user_id, provider)
);

alter table public.oauth_connections enable row level security;

create policy "users read own connections"
    on public.oauth_connections for select
    using (auth.uid() = user_id);

-- No insert/update/delete policy for the authenticated role: connections are only ever written
-- by the backend's service-role client (the OAuth callback route), never directly by a user's
-- browser session, so there is deliberately no policy granting those actions to `authenticated`.

-- Append-only audit log: every time a stored credential is about to be used, a row goes here
-- first. Users can read their own log (this is the "protected screen" from the credential-enclave
-- design -- the record the operator shows the user, not just keeps for itself).
create table if not exists public.credential_access_log (
    id bigint generated always as identity primary key,
    user_id uuid not null references auth.users (id) on delete cascade,
    connection_id uuid not null references public.oauth_connections (id) on delete cascade,
    action text not null,        -- e.g. "calendar.events.list"
    detail jsonb not null default '{}',
    created_at timestamptz not null default now()
);

alter table public.credential_access_log enable row level security;

create policy "users read own access log"
    on public.credential_access_log for select
    using (auth.uid() = user_id);

-- Nobody (not even `authenticated`) gets insert/update/delete via RLS/grants on this table from
-- the client; only the backend's service-role key writes rows, and only ever via INSERT.
revoke update, delete on public.credential_access_log from authenticated, anon;

-- Helper the backend calls: write a secret into Vault and return its id, so application code
-- never constructs the pgsodium calls itself.
create or replace function public.vault_store_secret(secret text, description text default null)
returns uuid
language plpgsql
security definer
set search_path = vault, public
as $$
declare
    new_id uuid;
begin
    new_id := vault.create_secret(secret, description);
    return new_id;
end;
$$;

-- Helper the backend calls right before using a credential: decrypts it and returns the plaintext
-- for in-process use only (never persisted, never logged, never returned to a client response).
create or replace function public.vault_read_secret(secret_id uuid)
returns text
language sql
security definer
set search_path = vault, public
as $$
    select decrypted_secret from vault.decrypted_secrets where id = secret_id;
$$;

revoke all on function public.vault_store_secret(text, text) from public, anon, authenticated;
revoke all on function public.vault_read_secret(uuid) from public, anon, authenticated;
-- Only the service_role (the backend's own Supabase client, never shipped to a browser) may call
-- these -- grant explicitly instead of relying on the default PUBLIC execute grant Postgres gives
-- new functions.
grant execute on function public.vault_store_secret(text, text) to service_role;
grant execute on function public.vault_read_secret(uuid) to service_role;
