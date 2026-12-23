# Seal owner activation

The Supabase project contains a private-by-policy configuration row in
`public.seal_owner_activation_config`. The activation code is stored as a
SHA-256 digest, not plaintext.

## Edge Function

Function: `seal-owner-activate`

POST JSON:
```json
{
  "sender_name": "exact in-game sender name",
  "activation_code": "//-digits-//"
}
```

The request must include `x-seal-bot-token`. Configure `SEAL_BOT_TOKEN`
as an Edge Function secret in Supabase Dashboard > Edge Functions > Secrets.
The built-in `SUPABASE_URL` and `SUPABASE_SERVICE_ROLE_KEY` are used only
inside the Edge Function. Never put the service-role key in the bot or app.

Before activation, set `owner_game_name` to the exact owner game name in the
configuration row. The function fails closed while it is unset. A successful
activation is one-time and returns role `owner`. Ten failed attempts trigger
a 15-minute lock.

## Important integration status

The function and database configuration are deployed. The native C bot still
needs an HTTPS client that forwards only private in-game mail matching the
activation syntax, together with the authenticated sender name. Do not claim
the activation flow is end-to-end until that client is implemented and tested.

## Incoming resource deposits

The current protocol parser reads the sender name, title, and body for a mail
record, but skips the attachment bytes without decoding them. The packet enum
contains report metadata and resource-help report response types, but the
current packet dispatcher does not request or parse those reports. Therefore
automatic deposit attribution is not yet implemented. Do not credit a member
from a raw resource-stock increase; it cannot identify the sender or amount.
