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
used, where the user can read that log. See `supabase/migrations/0001_oauth_vault.sql` for exactly
how that's implemented here (Supabase Vault instead of their custom vault service, a plain
append-only Postgres table instead of S3 Object Lock).

**Honest limitation vs. Pickle's actual design:** Pickle runs the credential-handling code inside
an AWS Nitro Enclave with remote attestation, so even Pickle's own employees structurally cannot
read a credential's plaintext without it being provably logged. This project runs on ordinary
Supabase/Vercel infrastructure: whoever holds the `SUPABASE_SERVICE_ROLE_KEY` (i.e., whoever
deploys this) *can* technically read vault secrets and could, with enough effort, defeat the
audit log at the database-admin level. What this design *does* guarantee is that the **application
code path** can't do that, and that an ordinary bug, SQL injection, or anyone with only the public
anon key cannot read another user's credentials or tamper with the access log. If you need the
stronger guarantee (operator-proof, not just app-proof), that's a materially larger project
(a real enclave, attestation, a public release pipeline) — flag it if that's actually the bar you
need, rather than assuming this reaches it.

**Scope, deliberately kept narrow for this first version:** only OAuth-based connections (Google
Calendar, read-only) — no password-based login automation to sites without official OAuth, and no
payment/card storage. Both of those are real features real agents (Pickle included) have, but
each is its own, much larger scope: password automation risks violating target sites' terms of
service and is far less reliable; payment/card storage is subject to PCI-DSS and Korean financial
regulation (전자금융거래법) that a hobby project should not casually take on. Add them later as
their own explicitly-scoped pieces of work, not folded into this one.

## Current deployment

Live at **https://aichat-hybrid-server.vercel.app** (Vercel project `aichat-hybrid-server`,
deployed via `vercel deploy --prod` from this directory). `/login` is reachable right now; the
root page and the Google-connect flow will 500 until the Supabase/Google env vars below are set
(`vercel env add <NAME> production`, then `vercel deploy --prod` again to pick them up).

## What you need to set up yourself

I (the assistant) cannot create accounts, register OAuth clients, or accept terms of service on
your behalf — these need a real human identity and a payment method on file. Everything below is
exact copy-paste steps; the code is already written and builds cleanly (`npm run build`) against
placeholder env vars.

### 1. Supabase project

1. Create a project at [supabase.com](https://supabase.com) (free tier is enough to start).
2. **Project Settings → API**: copy the **Project URL**, **anon public key**, and
   **service_role key** into your `.env.local` (copy `.env.example` → `.env.local` first).
3. **Database → Extensions**: confirm `supabase_vault` is enabled (on by default for new
   projects; if not, enable it there).
4. **SQL Editor**: paste and run `supabase/migrations/0001_oauth_vault.sql` once.
5. **Authentication → Providers**: confirm "Email" is enabled (it is by default) for the
   magic-link sign-in `/login` uses. **Authentication → URL Configuration**: add your deployed
   app's URL (and `http://localhost:3000` for local dev) to **Redirect URLs**.

### 2. Google Cloud OAuth client (for the Calendar connection, separate from app login)

1. [console.cloud.google.com](https://console.cloud.google.com) → create a project (any name).
2. **APIs & Services → Library**: enable **Google Calendar API**.
3. **APIs & Services → OAuth consent screen**: External, fill in the required fields. While it's
   in **Testing** mode you can add up to 100 test-user email addresses who can connect without
   Google's app-verification review; going to **Production** with the `calendar.readonly` scope
   requires Google's verification review (takes days, needs a privacy policy URL, etc.) — fine to
   defer until you have real users beyond yourself.
4. **APIs & Services → Credentials → Create Credentials → OAuth client ID**, type **Web
   application**. Add an **Authorized redirect URI**: `https://aichat-hybrid-server.vercel.app/api/auth/google/callback`
   (and `http://localhost:3000/api/auth/google/callback` for local dev).
5. Copy the **Client ID** and **Client secret** into `.env.local` as `GOOGLE_CLIENT_ID` /
   `GOOGLE_CLIENT_SECRET`.

### 3. Deploy

The Vercel project (`aichat-hybrid-server`) is already created and deployed, `APP_URL` and
`GOOGLE_REDIRECT_URI` are already set. Only the Supabase/Google secrets are missing:

```bash
cd server
vercel env add NEXT_PUBLIC_SUPABASE_URL production
vercel env add NEXT_PUBLIC_SUPABASE_ANON_KEY production
vercel env add SUPABASE_SERVICE_ROLE_KEY production
vercel env add GOOGLE_CLIENT_ID production
vercel env add GOOGLE_CLIENT_SECRET production
vercel deploy --prod
```

### 4. Try it

Visit your deployed URL → sign in with a magic-link email → "Google 캘린더 연결하기" → consent
screen → redirected back showing your next 10 Calendar events, and an access log entry for
`calendar.events.list` written *before* that fetch happened.

## Local development

```bash
cp .env.example .env.local   # fill in real values
npm install
npm run dev                  # http://localhost:3000
```

## Adding a second provider or action

Copy the pattern in `src/app/api/calendar/events/route.ts` exactly:
1. Authenticate the caller via `supabaseForUser()`.
2. Look up their `oauth_connections` row for that provider.
3. Call `recordAccessBeforeUse(...)` and let it throw before touching the token if the write fails.
4. Only then call `readSecret(...)` and use the token.
5. Never put the decrypted token in a response body, a log line, or a table column.
