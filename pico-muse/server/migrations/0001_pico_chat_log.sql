create table if not exists pico_chat_log (
  id bigint generated always as identity primary key,
  role text not null check (role in ('user', 'ai')),
  text text not null,
  created_at timestamptz not null default now()
);
