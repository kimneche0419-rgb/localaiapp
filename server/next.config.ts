import type { NextConfig } from "next";

const nextConfig: NextConfig = {
  /* config options here */
  // Every route here reads the caller's session cookie / their own DB rows (auth state, OAuth
  // connection status, audit log) -- nothing is static or safely cacheable across users, so the
  // experimental Cache Components model (which requires every dynamic access to be explicitly
  // wrapped) just adds friction with no upside for this app.
};

export default nextConfig;
