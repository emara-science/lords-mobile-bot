# Game report protocol parsing

This branch now routes the game response packet types
`_MSG_RESP_RESHELPREPORTINFO` (3421) and
`_MSG_RESP_MONSTERREPORTINFO` (3422) to `src/reports.c`.

The parser follows the report record layout used by the inspected 2.195-era
client data model:

- report version, serial ID, flags, timestamp, and report kind;
- resource report: result, .NET 7-bit-length UTF-8 counterpart name, then five
  32-bit resource quantities;
- monster report: location/result, monster ID and level, then the packed hero
  and damage fields through `EffectiveDamageTimes`.

Resource deposits are credited only when a successful resource report matches
exactly one pending request by counterpart name, resource kind, and amount.
The report serial is stored in the existing append-only journal event fields
for replay-safe deduplication; the journal record layout is unchanged.
Ambiguous or unmatched reports are not credited.

Monster reports are attributed to the bot's own logged-in character, since the
bot only has access to that account's report mailbox. The report serial is
used to avoid duplicate leaderboard entries. This does not automatically
collect hunt reports from every alliance member's private mailbox.

## Not yet end-to-end

The response parsers and packet dispatch are implemented and unit-tested.
The code still needs the correct request/metadata flow that causes the game
server to send the report records. The inspected public client source exposes
the report response data model but has a stubbed `CheckMail` method, so the
request payload must not be guessed. No live game packet capture or live
deposit has yet validated the request/response sequence or the meaning of
every report result code.

The native bot is also not yet connected to the Supabase Edge Function. The
owner activation function is deployed separately; the bot-side HTTPS client,
runtime bot token, owner identity provisioning, and cloud bank/hunt event sync
remain to be completed before calling the whole system operational.
