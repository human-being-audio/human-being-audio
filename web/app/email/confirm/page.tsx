import type { Metadata } from "next";
import Link from "next/link";
import { notFound } from "next/navigation";

import { pageMeta } from "../../../lib/metadata.ts";
import { emailListOn, tokenCheck } from "../../../server/email-list.ts";
import { run } from "../../../server/runtime.ts";

export const metadata: Metadata = {
  ...pageMeta("/email/confirm"),
  description: "Confirm your address for Human Being Audio's email.",
  // The link carries the address it confirms; no other site gets it.
  referrer: "no-referrer",
  robots: { index: false },
  title: "Confirm your email",
};

const TITLE = {
  expired: "That link has expired",
  invalid: "That link doesn’t work",
  ok: "Confirm your email",
} as const;

interface ConfirmPageProps {
  searchParams: Promise<Record<string, string | string[] | undefined>>;
}

// The link in the confirmation mail opens this page, and its button joins the list: opening the
// link alone, as a mail scanner does, adds no one.
const ConfirmPage = async ({ searchParams }: ConfirmPageProps) => {
  // Before the link's query is read, so a build without the list prerenders the 404.
  if (!(await run(emailListOn))) {
    notFound();
  }
  const { token } = await searchParams;
  const check = await run(tokenCheck(token));
  return (
    <main className="page" id="main">
      <div className="wrap">
        <div className="prose">
          <header className="page__head">
            <p className="page__eyebrow mono">Email</p>
            <h1>{TITLE[check.kind]}</h1>
            <p className="page__lede">
              {check.kind === "ok" ? (
                <>
                  Join the list as <strong>{check.email}</strong>: about one
                  email a month, plus one when a new plugin comes out.
                </>
              ) : (
                "Sign up again and we’ll send you a new link."
              )}
            </p>
          </header>
          {check.kind === "ok" ? (
            <form action="/api/email/confirm" method="post">
              <input name="token" type="hidden" value={String(token)} />
              <button className="btn btn--primary" type="submit">
                Confirm
              </button>
            </form>
          ) : (
            <p>
              <Link className="btn" href="/email">
                Sign up again
              </Link>
            </p>
          )}
        </div>
      </div>
    </main>
  );
};

export default ConfirmPage;
