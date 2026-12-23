-- Switched the OAuth provider from Google to Kakao: registering a Google Cloud OAuth client
-- requires the developer to be a legal adult (Google's own ToS/consent-screen setup), which
-- isn't something every user of this project can do. Kakao Developers has no such age gate.
-- No real users had signed in yet (users/oauth_connections were empty), so this is a plain
-- rename/cleanup rather than a data migration.

alter table users rename column google_sub to kakao_id;
alter table users drop column if exists email;
alter table users drop column if exists picture;
