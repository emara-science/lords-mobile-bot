-- SEAL Bank: atomic database operations and first-alliance bootstrap.
-- Privileged functions explicitly require an authenticated user and live in private schema.

drop policy if exists "leaders can manage roster" on public.alliance_members;

create policy "leaders insert roster"
on public.alliance_members for insert to authenticated
with check (private.has_alliance_role(alliance_id, array['leader']));

create policy "leaders update roster"
on public.alliance_members for update to authenticated
using (private.has_alliance_role(alliance_id, array['leader']))
with check (private.has_alliance_role(alliance_id, array['leader']));

create policy "leaders delete roster"
on public.alliance_members for delete to authenticated
using (private.has_alliance_role(alliance_id, array['leader']));

create or replace function private.create_alliance(
  alliance_name text,
  kingdom text,
  leader_game_name text
)
returns uuid
language plpgsql
security definer
set search_path = ''
as $$
declare
  caller_id uuid := auth.uid();
  new_alliance_id uuid;
  new_member_id uuid;
begin
  if caller_id is null then
    raise exception 'Authentication required';
  end if;
  if alliance_name is null or char_length(trim(alliance_name)) not between 2 and 80 then
    raise exception 'Alliance name must be 2-80 characters';
  end if;
  if leader_game_name is null or char_length(trim(leader_game_name)) not between 2 and 32 then
    raise exception 'Game name must be 2-32 characters';
  end if;

  insert into public.alliances(name, game_kingdom, created_by)
  values (trim(alliance_name), nullif(trim(kingdom), ''), caller_id)
  returning id into new_alliance_id;

  insert into public.alliance_members(alliance_id, user_id, game_name, role)
  values (new_alliance_id, caller_id, trim(leader_game_name), 'leader')
  returning id into new_member_id;

  insert into public.bank_accounts(alliance_id, member_id)
  values (new_alliance_id, new_member_id);

  insert into public.audit_logs(alliance_id, actor_id, action, entity_type, entity_id)
  values (new_alliance_id, caller_id, 'alliance_created', 'alliance', new_alliance_id);

  return new_alliance_id;
end;
$$;

create or replace function private.record_bank_transaction(
  target_alliance uuid,
  target_member uuid,
  tx_type text,
  food_change bigint default 0,
  stone_change bigint default 0,
  wood_change bigint default 0,
  ore_change bigint default 0,
  gold_change bigint default 0,
  tx_note text default null,
  linked_request uuid default null,
  game_transfer_verified boolean default false
)
returns uuid
language plpgsql
security definer
set search_path = ''
as $$
declare
  caller_id uuid := auth.uid();
  new_tx_id uuid;
begin
  if caller_id is null then
    raise exception 'Authentication required';
  end if;
  if not private.has_alliance_role(target_alliance, array['leader','bank_manager','bank_officer']) then
    raise exception 'Insufficient bank permissions';
  end if;
  if tx_type not in ('deposit','withdrawal','adjustment','reversal') then
    raise exception 'Invalid transaction type';
  end if;
  if food_change = 0 and stone_change = 0 and wood_change = 0 and ore_change = 0 and gold_change = 0 then
    raise exception 'Transaction cannot be empty';
  end if;
  if tx_type = 'deposit' and (food_change < 0 or stone_change < 0 or wood_change < 0 or ore_change < 0 or gold_change < 0) then
    raise exception 'Deposit amounts must be non-negative';
  end if;
  if tx_type = 'withdrawal' and (food_change > 0 or stone_change > 0 or wood_change > 0 or ore_change > 0 or gold_change > 0) then
    raise exception 'Withdrawal amounts must be non-positive';
  end if;

  update public.bank_accounts
  set food = food + food_change,
      stone = stone + stone_change,
      wood = wood + wood_change,
      ore = ore + ore_change,
      gold = gold + gold_change,
      updated_at = now()
  where alliance_id = target_alliance
    and member_id = target_member
    and food + food_change >= 0
    and stone + stone_change >= 0
    and wood + wood_change >= 0
    and ore + ore_change >= 0
    and gold + gold_change >= 0;

  if not found then
    raise exception 'Account not found or insufficient balance';
  end if;

  insert into public.bank_transactions(
    alliance_id, member_id, request_id, transaction_type,
    food_delta, stone_delta, wood_delta, ore_delta, gold_delta,
    verified_game_transfer, note, created_by
  )
  values (
    target_alliance, target_member, linked_request, tx_type,
    food_change, stone_change, wood_change, ore_change, gold_change,
    coalesce(game_transfer_verified, false), tx_note, caller_id
  )
  returning id into new_tx_id;

  insert into public.audit_logs(alliance_id, actor_id, action, entity_type, entity_id, details)
  values (
    target_alliance, caller_id, 'bank_transaction_recorded', 'bank_transaction', new_tx_id,
    jsonb_build_object('type', tx_type, 'member_id', target_member)
  );

  return new_tx_id;
end;
$$;

revoke all on function private.create_alliance(text, text, text) from public, anon;
revoke all on function private.record_bank_transaction(uuid, uuid, text, bigint, bigint, bigint, bigint, bigint, text, uuid, boolean) from public, anon;
grant execute on function private.create_alliance(text, text, text) to authenticated;
grant execute on function private.record_bank_transaction(uuid, uuid, text, bigint, bigint, bigint, bigint, bigint, text, uuid, boolean) to authenticated;
