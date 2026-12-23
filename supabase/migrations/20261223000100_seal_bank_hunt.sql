-- SEAL BANK + SEAL HUNT
-- Apply only to the NEW Supabase project created for this alliance.
-- This migration does not touch any existing Supabase project.

create extension if not exists pgcrypto;

create table if not exists public.alliances (
  id uuid primary key default gen_random_uuid(),
  name text not null check (char_length(name) between 2 and 80),
  game_kingdom text,
  created_by uuid not null references auth.users(id),
  created_at timestamptz not null default now()
);

create table if not exists public.alliance_members (
  id uuid primary key default gen_random_uuid(),
  alliance_id uuid not null references public.alliances(id) on delete cascade,
  user_id uuid not null references auth.users(id) on delete cascade,
  game_name text not null check (char_length(game_name) between 2 and 32),
  game_id text,
  role text not null default 'member'
    check (role in ('leader','bank_manager','bank_officer','auditor','member')),
  active boolean not null default true,
  joined_at timestamptz not null default now(),
  unique (alliance_id, user_id),
  unique (alliance_id, game_name)
);

create table if not exists public.bank_accounts (
  id uuid primary key default gen_random_uuid(),
  alliance_id uuid not null references public.alliances(id) on delete cascade,
  member_id uuid not null references public.alliance_members(id) on delete cascade,
  food bigint not null default 0 check (food >= 0),
  stone bigint not null default 0 check (stone >= 0),
  wood bigint not null default 0 check (wood >= 0),
  ore bigint not null default 0 check (ore >= 0),
  gold bigint not null default 0 check (gold >= 0),
  updated_at timestamptz not null default now(),
  unique (alliance_id, member_id)
);

create table if not exists public.bank_requests (
  id uuid primary key default gen_random_uuid(),
  alliance_id uuid not null references public.alliances(id) on delete cascade,
  member_id uuid not null references public.alliance_members(id) on delete cascade,
  request_type text not null check (request_type in ('deposit','withdrawal')),
  food bigint not null default 0 check (food >= 0),
  stone bigint not null default 0 check (stone >= 0),
  wood bigint not null default 0 check (wood >= 0),
  ore bigint not null default 0 check (ore >= 0),
  gold bigint not null default 0 check (gold >= 0),
  note text,
  status text not null default 'pending'
    check (status in ('pending','approved','rejected','completed','cancelled')),
  reviewed_by uuid references auth.users(id),
  reviewed_at timestamptz,
  created_at timestamptz not null default now(),
  check (food + stone + wood + ore + gold > 0)
);

-- Append-only transaction history. Corrections should be recorded as
-- compensating transactions, never by editing or deleting old entries.
create table if not exists public.bank_transactions (
  id uuid primary key default gen_random_uuid(),
  alliance_id uuid not null references public.alliances(id) on delete cascade,
  member_id uuid not null references public.alliance_members(id) on delete cascade,
  request_id uuid references public.bank_requests(id),
  transaction_type text not null
    check (transaction_type in ('deposit','withdrawal','adjustment','reversal')),
  food_delta bigint not null default 0,
  stone_delta bigint not null default 0,
  wood_delta bigint not null default 0,
  ore_delta bigint not null default 0,
  gold_delta bigint not null default 0,
  verified_game_transfer boolean not null default false,
  note text,
  created_by uuid not null references auth.users(id),
  created_at timestamptz not null default now(),
  check (food_delta <> 0 or stone_delta <> 0 or wood_delta <> 0 or ore_delta <> 0 or gold_delta <> 0)
);

create table if not exists public.hunt_reports (
  id uuid primary key default gen_random_uuid(),
  alliance_id uuid not null references public.alliances(id) on delete cascade,
  member_id uuid not null references public.alliance_members(id) on delete cascade,
  monster_level smallint not null check (monster_level between 1 and 5),
  monster_type text not null check (char_length(monster_type) between 2 and 40),
  monster_count smallint not null default 1 check (monster_count between 1 and 100),
  hits smallint not null default 1 check (hits between 1 and 1000),
  evidence_url text,
  occurred_at timestamptz not null default now(),
  created_at timestamptz not null default now()
);

create table if not exists public.audit_logs (
  id bigint generated always as identity primary key,
  alliance_id uuid not null references public.alliances(id) on delete cascade,
  actor_id uuid references auth.users(id),
  action text not null,
  entity_type text not null,
  entity_id uuid,
  details jsonb not null default '{}'::jsonb,
  created_at timestamptz not null default now()
);

create index if not exists alliance_members_user_idx on public.alliance_members(user_id, alliance_id);
create index if not exists bank_requests_queue_idx on public.bank_requests(alliance_id, status, created_at desc);
create index if not exists bank_transactions_member_idx on public.bank_transactions(alliance_id, member_id, created_at desc);
create index if not exists hunt_reports_leaderboard_idx on public.hunt_reports(alliance_id, occurred_at desc, monster_type, monster_level);
create index if not exists audit_logs_alliance_idx on public.audit_logs(alliance_id, created_at desc);

-- These narrowly scoped SECURITY DEFINER helpers live outside the exposed
-- public schema to avoid recursive RLS evaluation on alliance_members.
create schema if not exists private;
revoke all on schema private from public, anon;
grant usage on schema private to authenticated;

create or replace function private.is_alliance_member(target_alliance uuid)
returns boolean
language sql stable security definer
set search_path = ''
as $$
  select (select auth.uid()) is not null and exists (
    select 1 from public.alliance_members m
    where m.alliance_id = target_alliance
      and m.user_id = (select auth.uid())
      and m.active
  );
$$;

create or replace function private.has_alliance_role(target_alliance uuid, allowed_roles text[])
returns boolean
language sql stable security definer
set search_path = ''
as $$
  select (select auth.uid()) is not null and exists (
    select 1 from public.alliance_members m
    where m.alliance_id = target_alliance
      and m.user_id = (select auth.uid())
      and m.active
      and m.role = any(allowed_roles)
  );
$$;

revoke all on function private.is_alliance_member(uuid) from public, anon;
revoke all on function private.has_alliance_role(uuid, text[]) from public, anon;
grant execute on function private.is_alliance_member(uuid) to authenticated;
grant execute on function private.has_alliance_role(uuid, text[]) to authenticated;

alter table public.alliances enable row level security;
alter table public.alliance_members enable row level security;
alter table public.bank_accounts enable row level security;
alter table public.bank_requests enable row level security;
alter table public.bank_transactions enable row level security;
alter table public.hunt_reports enable row level security;
alter table public.audit_logs enable row level security;

create policy "alliance members can view their alliance"
on public.alliances for select to authenticated
using (private.is_alliance_member(id));

create policy "members can view their roster"
on public.alliance_members for select to authenticated
using (private.is_alliance_member(alliance_id));

create policy "leaders can manage roster"
on public.alliance_members for all to authenticated
using (private.has_alliance_role(alliance_id, array['leader']))
with check (private.has_alliance_role(alliance_id, array['leader']));

create policy "members view own bank account, officers view all"
on public.bank_accounts for select to authenticated
using (
  private.has_alliance_role(alliance_id, array['leader','bank_manager','bank_officer','auditor'])
  or exists (
    select 1 from public.alliance_members m
    where m.id = member_id and m.user_id = (select auth.uid()) and m.active
  )
);

create policy "officers update bank accounts"
on public.bank_accounts for update to authenticated
using (private.has_alliance_role(alliance_id, array['leader','bank_manager','bank_officer']))
with check (private.has_alliance_role(alliance_id, array['leader','bank_manager','bank_officer']));

create policy "members create own bank requests"
on public.bank_requests for insert to authenticated
with check (
  private.is_alliance_member(alliance_id)
  and exists (
    select 1 from public.alliance_members m
    where m.id = member_id and m.user_id = (select auth.uid()) and m.active
  )
);

create policy "members see own requests, officers see queue"
on public.bank_requests for select to authenticated
using (
  private.has_alliance_role(alliance_id, array['leader','bank_manager','bank_officer','auditor'])
  or exists (
    select 1 from public.alliance_members m
    where m.id = member_id and m.user_id = (select auth.uid()) and m.active
  )
);

create policy "officers review requests"
on public.bank_requests for update to authenticated
using (private.has_alliance_role(alliance_id, array['leader','bank_manager','bank_officer']))
with check (private.has_alliance_role(alliance_id, array['leader','bank_manager','bank_officer']));

create policy "members and officers view ledger"
on public.bank_transactions for select to authenticated
using (
  private.has_alliance_role(alliance_id, array['leader','bank_manager','bank_officer','auditor'])
  or exists (
    select 1 from public.alliance_members m
    where m.id = member_id and m.user_id = (select auth.uid()) and m.active
  )
);

create policy "officers append ledger entries"
on public.bank_transactions for insert to authenticated
with check (private.has_alliance_role(alliance_id, array['leader','bank_manager','bank_officer']));

create policy "members submit own hunt reports"
on public.hunt_reports for insert to authenticated
with check (
  private.is_alliance_member(alliance_id)
  and exists (
    select 1 from public.alliance_members m
    where m.id = member_id and m.user_id = (select auth.uid()) and m.active
  )
);

create policy "alliance members view hunt board"
on public.hunt_reports for select to authenticated
using (private.is_alliance_member(alliance_id));

create policy "auditors and leaders view audit log"
on public.audit_logs for select to authenticated
using (private.has_alliance_role(alliance_id, array['leader','auditor']));

create policy "officers append audit log"
on public.audit_logs for insert to authenticated
with check (private.has_alliance_role(alliance_id, array['leader','bank_manager','bank_officer']));
