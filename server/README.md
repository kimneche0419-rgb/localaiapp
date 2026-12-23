# AiChat Server — OAuth-connected hybrid backend

Local AiChat (Android app, `../android-app/`) stays exactly as it is: on-device SLM, no account,
no server. This is a **separate, optional** web backend for the one class of task local AiChat
structurally cannot do — anything that needs to act on a *third-party account* (read your Google
Calendar, etc.) using credentials stored centrally, for potentially many users, not just one
phone's owner.

## Why this exists, and what it deliberately does *not* do

This follows the design principles published by Pickle's open-sourced
[`credential-enclave`](https://github.com/pickle-com/credential-enclave): a credential's plaintext
never sits in an ordinary database row, and every use of a credential is logged *before* it's
used, where the user can read that log. See `supabase/migrations/0001_init.sql` for exactly how
that's implemented here (pgcrypto's `pgp_sym_encrypt`/`pgp_sym_decrypt` instead of their custom
vault service, a Postgres audit table instead of S3 Object Lock).

**Honest limitation vs. Pickle's actual design:** Pickle runs the credential-handling code inside
an AWS Nitro Enclave with remote attestation, so even Pickle's own employees structurally cannot
read a credential's plaintext without it being provably logged. This project runs on ordinary
Neon/Vercel infrastructure: whoever holds `DATABASE_URL`/`TOKEN_ENCRYPTION_KEY` (i.e., whoever
deploys this) *can* technically decrypt stored tokens and could, with enough effort, rewrite the
audit log at the database-admin level — see the comment above `credential_access_log` in the
migration file for exactly why (Postgres table owners keep implicit DML rights regardless of
`REVOKE`; a real DB-level block would need a second, non-owner Postgres role, not built for this
first version). What this design *does* guarantee is that the **application code path** (every
route under `src/app/api/`) can't do that — no route ever returns a decrypted token, logs one, or
skips the audit write. If you need the stronger, operator-proof guarantee, that's a materially
larger project (a real enclave, attestation, a public release pipeline) — flag it if that's
actually the bar you need, rather than assuming this reaches it.

**Scope, deliberately kept narrow for this first version:** only OAuth-based connections (Google
Calendar, read-only) — no password-based login automation to sites without official OAuth, and no
payment/card storage. Both of those are real features real agents (Pickle included) have, but
each is its own, much larger scope: password automation risks violating target sites' terms of
service and is far less reliable; payment/card storage is subject to PCI-DSS and Korean financial
regulation (전자금융거래법) that a hobby project should not casually take on. Add them later as
their own explicitly-scoped pieces of work, not folded into this one.

## Current deployment

Live at **https://aichat-hybrid-server.vercel.app** (Vercel project `aichat-hybrid-server`).
`/login` and `/` are fully working right now — a real Neon Postgres database is provisioned and
migrated, `DATABASE_URL` and `TOKEN_ENCRYPTION_KEY` are already set in Vercel. The one thing still
missing is a **real Google OAuth client** (`GOOGLE_CLIENT_ID`/`GOOGLE_CLIENT_SECRET`); until
that's set, clicking "Google로 로그인" redirects to Google and fails there, since no client is
registered yet.

### Why Supabase isn't used (anymore)

The first version of this used Supabase (Postgres + Auth + Vault). Creating a Supabase project
requires accepting Supabase's own marketplace terms interactively in a browser — something I
can't do on your behalf. Instead this now uses **Neon Postgres via the Vercel Marketplace**,
whose terms were *already accepted* on this Vercel account, so I could provision a real database
and run the migration myself with no further action from you. The tradeoff: Supabase Auth (magic
links) is gone too, replaced by a combined "Google sign-in doubles as login" flow (see
`src/app/api/auth/google/*`) and a hand-rolled session-cookie table — one OAuth client now serves
both login and the Calendar grant, which is also simpler, not just a workaround.

## What you need to set up yourself

I cannot register an OAuth client or accept Google's terms of service on your behalf — this needs
a real human identity. This is the only remaining manual step.

### Google Cloud OAuth client

1. [console.cloud.google.com](https://console.cloud.google.com) → create a project (any name).
2. **APIs & Services → Library**: enable **Google Calendar API**.
3. **APIs & Services → OAuth consent screen**: External, fill in the required fields. While it's
   in **Testing** mode you can add up to 100 test-user email addresses who can sign in/connect
   without Google's app-verification review; going to **Production** with the
   `calendar.readonly` scope requires Google's verification review (takes days, needs a privacy
   policy URL, etc.) — fine to defer until you have real users beyond yourself.
4. **APIs & Services → Credentials → Create Credentials → OAuth client ID**, type **Web
   application**. Add an **Authorized redirect URI**:
   `https://aichat-hybrid-server.vercel.app/api/auth/google/callback`
   (and `http://localhost:3000/api/auth/google/callback` for local dev).
5. Set the two values and redeploy:
   ```bash
   cd server
   vercel env add GOOGLE_CLIENT_ID production
   vercel env add GOOGLE_CLIENT_SECRET production
   vercel deploy --prod
   ```

### Try it

Visit the deployed URL → "Google로 로그인" → consent screen (now includes Calendar read access in
the same grant) → redirected back showing your next 10 Calendar events, and an access log entry
for `calendar.events.list` written *before* that fetch happened.

## Local development

```bash
cp .env.example .env.local   # fill in real values (or `vercel env pull .env.local` for the real
                              # DATABASE_URL/TOKEN_ENCRYPTION_KEY already set in Vercel)
npm install
npm run dev                  # http://localhost:3000
```

## Adding a second provider or action

Copy the pattern in `src/app/api/calendar/events/route.ts` exactly:
1. Authenticate the caller via `getSessionUser()`.
2. Look up their `oauth_connections` row for that provider.
3. Call `recordAccessBeforeUse(...)` and let it throw before touching the token if the write fails.
4. Only then call `decryptToken(...)` and use the token.
5. Never put the decrypted token in a response body, a log line, or a table column.
