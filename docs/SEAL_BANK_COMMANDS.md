# SEAL Bank & Hunt command reference

The configured command prefix is `$`.

## Member commands

| Command | Purpose |
|---|---|
| `$bank` or `$bank help` | Show the bank command help. |
| `$bank bal` | Show your own recorded resource balance. |
| `$bank balance` | Alias for `$bank bal`. |
| `$bank bal PLAYER` | Show another member's balance (configured administrator only). |
| `$bank deposit food 25m` | Create a deposit request for 25 million food. |
| `$bank deposit stone 5m` | Create a deposit request for 5 million stone. |
| `$bank withdraw wood 2m` | Request 2 million wood. Eligible requests start delivery automatically. |
| `$bank withdraw ore 500k` | Request 500 thousand ore. |
| `$hunt report monster 3 1 5` | Record monster type, level, monster count, and hits. |
| `$hunt top` | Show the hunt leaderboard. |
| `$hunt leaderboard` | Alias for `$hunt top`. |

Supported resources: `food`, `stone` (also `rock`), `wood`, `ore`, `gold`.
Amount suffixes: `k` = thousand, `m` = million, `b` = billion. Use a positive integer, for example `2500000` or `2.5m` is not supported; use `2500k` instead.

## Administrator commands

| Command | Purpose |
|---|---|
| `$bank queue` | List pending deposit and withdrawal requests. |
| `$bank approve ID` | Manually retry/approve a pending request. Deposit approval must only happen after the actual in-game resources are verified. Withdrawals are automatically attempted for eligible members. |
| `$bank reject ID` | Reject a pending request. |
| `$bank reconcile ID done` | Reconcile an approved withdrawal after checking that the transfer actually completed. |
| `$bank reconcile ID failed` | Reconcile an approved withdrawal after checking that it did not complete. |

Replace `ID` with the numeric request number returned by the bot.

## Automatic withdrawal rules

A withdrawal is attempted automatically after the request is recorded only when:
- the requester is an active member in the loaded alliance roster;
- their ledger balance covers the requested resource amount;
- the amount fits the transfer engine's supported size;
- the transfer engine and Trading Post capacity are available;
- the bot has enough of that resource after its configured reserve; and
- no other approved withdrawal is unresolved.

If any condition is not met, the request remains pending and no ledger debit occurs. The bot debits the member only after the transfer state reports completion. A failed transfer does not debit the ledger.

## Deposits

A deposit request does not increase the member's balance. The in-game transfer must first be checked as received, then an administrator can use `$bank approve ID` to credit it. Automatic deposit approval is intentionally disabled until the bot can reliably identify and verify incoming resource transfers.

## Important current limitations

- The local journal file is `seal_bank.journal`; preserve it when moving the bot.
- The local journal is not yet synchronized with Supabase.
- Hunt reports are entered manually; they are not parsed automatically from game reports.
- No private-message-only owner bootstrap command is enabled yet. The current administrator identity comes from the configured `admin.name`; do not share a static master password in guild chat or embed one in the executable.
