# AiChat Server — OAuth-connected hybrid backend

Local AiChat (Android app, `../android-app/`) stays exactly as it is: on-device SLM, no account,
no server. This is a **separate, optional** web backend for the one class of task local AiChat
structurally cannot do — anything that needs to act on a *third-party account* (read your Kakao
Talk Calendar, etc.) using credentials stored centrally, for potentially many users, not just one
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

**Scope, deliberately kept narrow for this first version:** only OAuth-based connections (Kakao
Talk Calendar) — no password-based login automation to sites without official OAuth, and no
payment/card storage. Both of those are real features real agents (Pickle included) have, but
each is its own, much larger scope: password automation risks violating target sites' terms of
service and is far less reliable; payment/card storage is subject to PCI-DSS and Korean financial
regulation (전자금융거래법) that a hobby project should not casually take on. Add them later as
their own explicitly-scoped pieces of work, not folded into this one.

## Current deployment

Live at **https://aichat-hybrid-server.vercel.app** (Vercel project `aichat-hybrid-server`).
`/login` and `/` are fully working right now — a real Neon Postgres database is provisioned and
migrated, `DATABASE_URL`, `TOKEN_ENCRYPTION_KEY`, and `KAKAO_REDIRECT_URI` are already set in
Vercel. The one thing still missing is a **real Kakao REST API key**
(`KAKAO_REST_API_KEY`); until that's set, clicking "카카오로 로그인" redirects to Kakao and fails
there, since no app is registered to that key yet.

### Why Google isn't used

The first two versions of this targeted Google Calendar, then Supabase for persistence. Both got
replaced: Supabase required accepting marketplace terms interactively in a browser (routed around
with Neon instead, see below), but **Google Cloud requires the developer registering the OAuth
client to be a legal adult** — real ToS/consent-screen setup that can't be done by or for a minor.
Kakao Developers has no such gate (registering an app works from age 14), so this now targets
**Kakao Login + Talk Calendar** instead of Google Calendar. One real tradeoff: Kakao's Talk
Calendar scope, like Google's calendar scope, only works for the app owner and registered test
members until Kakao's own business-info review approves it for the general public — same
"Testing mode" shape as Google had, just a different reviewer.

### Why Supabase isn't used

Creating a Supabase project requires accepting Supabase's own marketplace terms interactively in
a browser — something I can't do on your behalf. Instead this uses **Neon Postgres via the Vercel
Marketplace**, whose terms were *already accepted* on this Vercel account, so I could provision a
real database and run the migration myself with no further action from you. The tradeoff:
Supabase Auth (magic links) is gone too, replaced by a combined "Kakao sign-in doubles as login"
flow (see `src/app/api/auth/kakao/*`) and a hand-rolled session-cookie table — one OAuth client
now serves both login and the Calendar grant, which is also simpler, not just a workaround.

## What you need to set up yourself

I cannot register a Kakao app on your behalf — this needs a real Kakao account (any age, no
business entity required). This is the only remaining manual step.

### Kakao Developers app

1. [developers.kakao.com](https://developers.kakao.com) → 로그인 → **내 애플리케이션 → 애플리케이션
   추가하기** (any name).
2. **앱 키**: copy the **REST API 키**.
3. **카카오 로그인 → 활성화 설정**: turn ON. **Redirect URI**: add
   `https://aichat-hybrid-server.vercel.app/api/auth/kakao/callback`
   (and `http://localhost:3000/api/auth/kakao/callback` for local dev).
4. **카카오 로그인 → 동의항목**: find **톡캘린더(Talk Calendar)** and set it to "필수 동의" or
   "선택 동의". While the app is new/unreviewed, this scope only works for you and anyone added
   under **앱 설정 → 팀 관리** as a team member — Kakao's "추가 기능 신청" business review is what
   unlocks it for the general public later, fine to defer.
5. (Optional) **보안**: if you turn on **Client Secret**, copy it too; otherwise leave
   `KAKAO_CLIENT_SECRET` unset.
6. Set the values and redeploy:
   ```bash
   cd server
   vercel env add KAKAO_REST_API_KEY production
   vercel env add KAKAO_CLIENT_SECRET production   # only if you enabled it above
   vercel deploy --prod
   ```

### Try it

Visit the deployed URL → "카카오로 로그인" → consent screen (now includes Talk Calendar access in
the same grant) → redirected back showing your next 30 days of calendar events, and an access log
entry for `calendar.events.list` written *before* that fetch happened.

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
