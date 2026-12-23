-- Replaced Kakao OAuth login with Clerk (hosted auth, no OAuth-provider registration needed at
-- all), and replaced the Google/Kakao Calendar integration with server-queued actions dispatched
-- as push notifications to the phone, executed by the Android app's existing local engine. No
-- real users had signed in through the Kakao flow yet, so this drops that data outright rather
-- than migrating it.

alter table users rename column kakao_id to clerk_user_id;

drop table if exists credential_access_log;
drop table if exists oauth_connections;
drop table if exists sessions;

create table if not exists scheduled_actions (
  id uuid primary key default gen_random_uuid(),
  user_id uuid not null references users(id) on delete cascade,
  prompt text not null,
  hour smallint not null check (hour between 0 and 23),
  minute smallint not null check (minute between 0 and 59),
  repeat_daily boolean not null default true,
  enabled boolean not null default true,
  -- YYYY-MM-DD in Asia/Seoul, so the dispatch cron can tell "already sent today" from "due again
  -- tomorrow" without timezone-conversion bugs in SQL.
  last_dispatched_date text,
  created_at timestamptz not null default now()
);

create table if not exists device_tokens (
  id uuid primary key default gen_random_uuid(),
  user_id uuid not null references users(id) on delete cascade,
  onesignal_player_id text not null,
  created_at timestamptz not null default now(),
  unique (user_id, onesignal_player_id)
);

create table if not exists action_dispatch_log (
  id bigserial primary key,
  action_id uuid not null references scheduled_actions(id) on delete cascade,
  user_id uuid not null references users(id) on delete cascade,
  status text not null,
  detail jsonb not null default '{}'::jsonb,
  dispatched_at timestamptz not null default now()
);
