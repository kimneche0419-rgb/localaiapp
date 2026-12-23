import { clerkMiddleware, createRouteMatcher } from "@clerk/nextjs/server";

/** /api/dispatch-actions is a Vercel Schedules function target (see vercel.json) -- it has no
 * public URL at all, Vercel's scheduler is the only caller, so it never reaches this middleware
 * and doesn't need an entry here. */
const isPublicRoute = createRouteMatcher(["/", "/sign-in(.*)", "/sign-up(.*)"]);

export default clerkMiddleware(async (auth, req) => {
  if (!isPublicRoute(req)) {
    await auth.protect();
  }
});

export const config = {
  matcher: ["/((?!_next|.*\\.[\\w]+$).*)", "/(api|trpc)(.*)"],
};
