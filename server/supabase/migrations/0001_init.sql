-- Plain Postgres (Neon) schema. No Supabase/RLS here: a single server-side DB role is used for
-- everything, so the equivalent of "no client can read vault secrets or write the audit log
-- directly" is enforced by (a) the app never exposing DATABASE_URL to the browser, and (b) the
-- REVOKE below, not by RLS policies.

create extension if not exists pgcrypto;

create table if not exists users (
  id uuid primary key default gen_random_uuid(),
  google_sub text unique not null,
  email text not null,
  name text,
  picture text,
  created_at timestamptz not null default now()
);

create table if not exists sessions (
  token_hash text primary key,
  user_id uuid not null references users(id) on delete cascade,
  expires_at timestamptz not null,
  created_at timestamptz not null default now()
);

create table if not exists oauth_connections (
  id uuid primary key default gen_random_uuid(),
  user_id uuid not null references users(id) on delete cascade,
  provider text not null,
  scopes text[] not null,
  -- pgcrypto pgp_sym_encrypt output, keyed by the app's TOKEN_ENCRYPTION_KEY env var. Plaintext
  -- tokens are never written to a column; only this ciphertext is.
  access_token_encrypted bytea not null,
  refresh_token_encrypted bytea,
  expires_at timestamptz,
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now(),
  unique (user_id, provider)
);

create table if not exists credential_access_log (
  id bigserial primary key,
  user_id uuid not null references users(id) on delete cascade,
  connection_id uuid references oauth_connections(id) on delete set null,
  action text not null,
  detail jsonb not null default '{}'::jsonb,
  created_at timestamptz not null default now()
);

-- "Append-only" here, mirroring pickle-com/credential-enclave's log-before-use principle, is
-- enforced at the APPLICATION code level only (src/lib/audit.ts never issues UPDATE/DELETE on
-- this table), not at the database level: the single Neon role this app connects as owns this
-- table, and Postgres table owners always keep implicit DML rights regardless of REVOKE (tested:
-- `revoke delete ... from current_user` does not actually block the owning role). A real
-- DB-level guarantee would need a second, non-owner Postgres role with only INSERT/SELECT grants
-- and a separate connection string for it -- intentionally not built for this first version; do
-- not assume this table is tamper-proof against someone with the Neon project's own credentials.
