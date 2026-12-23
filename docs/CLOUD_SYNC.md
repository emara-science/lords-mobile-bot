# Seal cloud synchronization

The bot publishes its alliance roster, locally recorded game hunt reports, and SEAL BANK ledger snapshot to the project's Supabase Edge Function.

## Configuration

Add this line to the configuration file passed as the bot's first command-line argument:

```ini
cloud.sync_token=<the private token provisioned for this bot>
```

Do not commit the token or include it in a public repository. The token is scoped to the Seal bot sync endpoint; it is not a Supabase service-role key.

## Schedule

- On startup, the bot sends the loaded alliance roster and up to 500 locally retained game hunt reports.
- Every 12 hours, it requests a fresh alliance-member list from the game server, waits for the completed response, then uploads the new snapshot.
- A changed bank journal triggers a cloud snapshot after a short 30-second debounce; a failed request is retried after five minutes. The local journal remains the source of truth, so an offline period does not stop local recording.
- Each successful bank snapshot upserts balances and request states, and inserts confirmed deposit/withdraw transactions using idempotency keys to prevent duplicate credits in the cloud.
- The cloud stores the latest 4,096 transaction records present in the local journal snapshot; previously uploaded rows remain in Supabase.
- Member matching is case-insensitive. The database keeps one row per normalized player name within an alliance.
- Members absent from a completed non-empty snapshot are marked inactive rather than deleted.

## Data tables

The bot uses its own `seal_bot_*` tables, separate from the older application tables. These tables have RLS enabled and no direct grants to `anon` or `authenticated`; writes are accepted only through the authenticated Edge Function.

## Current limitations

- Hunt records are synchronized only after the bot has actually received and parsed the corresponding game report. The request-side protocol that asks the game server for mailbox report records is not yet verified, so this does not guarantee a fresh server-side hunt-report pull every 12 hours.
- The bot currently reads the mailbox of its own logged-in game account. It cannot read private hunt reports from every alliance member.
- Hunt records are still limited to reports the bot has already received; automatic mailbox retrieval from the game server is not implemented.
- The companion dashboard reads bank balances, request states, and transaction history from Supabase. The dashboard is a responsive web app; it has not yet been deployed to a public hosting URL.
- No live Lords Mobile session has yet validated a real deposit/withdrawal and the resulting cloud ledger end to end.
