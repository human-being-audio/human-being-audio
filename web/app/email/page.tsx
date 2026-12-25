import type { Metadata } from "next";
import Link from "next/link";
import { notFound } from "next/navigation";
import type { ReactNode } from "react";

import type { SignupStatus } from "../../lib/email-list.ts";
import { isSignupStatus } from "../../lib/email-list.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { SUPPORT_EMAIL } from "../../lib/store.ts";
import { emailListOn } from "../../server/email-list.ts";
import { run } from "../../server/runtime.ts";
import EmailSignup from "../email-signup.tsx";

export const metadata: Metadata = {
  ...pageMeta("/email"),
  description:
    "Human Being Audio's email: about one a month on what changed in the plugins, plus one when a new plugin comes out.",
  robots: { index: false },
  title: "Email list",
};

interface EmailPageProps {
  searchParams: Promise<Record<string, string | string[] | undefined>>;
}

const support = <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>;

const STATUS: Record<
  SignupStatus,
  { title: string; body: ReactNode; form: boolean }
> = {
  address: {
    body: "The address didn’t look right, so nothing was sent.",
    form: true,
    title: "Check your email address",
  },
  already: {
    body: "We send an inbox one link a day, and today’s has already gone to this one. Open it and press Confirm to join with the address you gave first, or ask again tomorrow to use another.",
    form: false,
    title: "Today’s link is already sent",
  },
  confirmed: {
    body: (
      <>
        You’re on the list. Every email has a link to leave it, or write to{" "}
        {support}.
      </>
    ),
    form: false,
    title: "You’re subscribed",
  },
  expired: {
    body: "The link in that email has expired. Enter your address again and we’ll send a new one.",
    form: true,
    title: "That link has expired",
  },
  failed: {
    body: (
      <>
        Something went wrong on our side and nothing was changed. Please try
        again in a few minutes, or write to {support}.
      </>
    ),
    form: true,
    title: "That didn’t work",
  },
  invalid: {
    body: "That link isn’t one we sent, or it was cut short. Enter your address again and we’ll send a new one.",
    form: true,
    title: "That link doesn’t work",
  },
  sent: {
    body: "We’ve sent you an email with a link. Open it and press Confirm to join. Nothing more happens until you do.",
    form: false,
    title: "Check your inbox",
  },
};

// Where the signup and confirm routes land, saying what happened; with no status, the list's own
// page. Absent until the list is configured.
const EmailPage = async ({ searchParams }: EmailPageProps) => {
  // Read searchParams before gating so runtime env configuration takes effect without a rebuild.
  const { status } = await searchParams;
  if (!(await run(emailListOn))) {
    notFound();
  }
  const shown = isSignupStatus(status) ? STATUS[status] : null;
  return (
    <main className="page" id="main">
      <div className="wrap">
        <div className="prose">
          <header className="page__head">
            <p className="page__eyebrow mono">Email</p>
            <h1>{shown?.title ?? "Our email"}</h1>
            <p className="page__lede">
              {shown?.body ??
                "About one email a month on what changed in our plugins, plus one when a new plugin comes out. Nothing else."}
            </p>
          </header>
          {(shown === null || shown.form) && (
            <EmailSignup id="signup" invalid={status === "address"} />
          )}
          <p className="muted">
            <Link href="/privacy#email">What the list holds</Link>
          </p>
        </div>
      </div>
    </main>
  );
};

export default EmailPage;
