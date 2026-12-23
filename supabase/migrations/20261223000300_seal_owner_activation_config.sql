create table if not exists public.seal_owner_activation_config (
  id smallint primary key default 1 check (id = 1),
  owner_game_name text,
  activation_code_hash text not null,
  activated boolean not null default false,
  activated_game_name text,
  activated_at timestamptz,
  failed_attempts integer not null default 0 check (failed_attempts >= 0),
  locked_until timestamptz,
  updated_at timestamptz not null default now()
);

alter table public.seal_owner_activation_config enable row level security;
revoke all on public.seal_owner_activation_config from public, anon, authenticated;
grant all on public.seal_owner_activation_config to service_role;

-- The activation value is stored only as a SHA-256 digest, never as plaintext.
insert into public.seal_owner_activation_config (id, activation_code_hash)
values (1, '7d3a4ec66f5ec9f83a6341fbc0bf2b49d5698d4d49fd0e1ca034c336ad7b2f94')
on conflict (id) do nothing;
