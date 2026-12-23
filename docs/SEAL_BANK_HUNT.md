# SEAL BANK + SEAL HUNT

This feature set is designed to live inside the existing native C bot. It is not a separate web dashboard.

## Scope

- Resource ledger for food, stone, wood, ore, and gold.
- Deposit requests with officer verification; eligible withdrawals are automatically queued for transfer when the member has sufficient ledger balance and the bot has available stock.
- Append-only transaction history; corrections use reversal entries.
- Hunt reports with monster type, level, count, hits, timestamp, and optional evidence.
- Alliance hunt board and leaderboards derived from recorded reports.
- Optional synchronization with a dedicated Supabase project.

Actual in-game resource delivery remains a manual, human-confirmed action. A ledger entry must not be treated as proof that the game transfer happened.

## Supabase setup

1. Create a NEW Supabase project dedicated to this alliance.
2. Open the SQL Editor in that new project.
3. Run the migrations in timestamp order, including `20261223000100_seal_bank_hunt.sql` and `20261223000200_seal_bank_atomic_operations.sql`.
4. Enable email or another suitable authentication method.
5. Create alliance and member records only after the first authorized leader account is authenticated.
6. Configure the bot's optional sync endpoint only after native authentication and request signing are implemented.

The two database migrations have been applied to the dedicated new Supabase project and checked. The native bot journal and command workflow are implemented locally; native-to-Supabase synchronization is not enabled yet. Eligible withdrawals are now attempted automatically; requests remain pending if the balance, bot stock, Trading Post capacity, or transfer state prevents immediate delivery.

## Security requirements before enabling sync

- Never put a Supabase `service_role` or secret key in the bot, its config, or the repository.
- A publishable/anon key is not an authorization mechanism. Every user must authenticate and be checked by RLS.
- Keep game account credentials separate from Supabase credentials.
- Do not accept client-supplied role names as proof of authority.
- Do not allow members to directly edit balances or delete transaction history.
- Record who verified the real in-game transfer and when.
- Keep audit events for approvals, reversals, and role changes.

## Hunt monitoring data model

Each report records the submitting member, monster type, monster level, monster count, number of hits, event time, and optional evidence URL. Reports are visible to active alliance members. Officers can review the board and investigate duplicate or suspicious reports.

## Current implementation status

- [x] Dedicated Supabase schema template with RLS policies.
- [x] Native C append-only journal for deposit/withdrawal requests, balances, and hunt reports.
- [x] In-game command handlers; eligible member withdrawals start automatically and debit only after the transfer state reports completion.
- [ ] Automatic deposit verification from reliable incoming game-transfer evidence.
- [x] Manual hunt report capture and an in-game hits leaderboard.
- [ ] Secure native-to-Supabase synchronization endpoint and authenticated client.
- [ ] End-to-end tests against the NEW Supabase project.
- [ ] Windows and Linux build verification.

Do not describe the feature as production-ready until the remaining items have been implemented and tested.
