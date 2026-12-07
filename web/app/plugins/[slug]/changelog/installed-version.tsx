"use client";

import Link from "next/link";
import { useEffect, useSyncExternalStore } from "react";

import { installedVersion, versionAnchor } from "../../../../lib/changelog.ts";

interface InstalledVersionNoteProps {
  name: string;
  versions: readonly string[];
  // The newest published release, read on the server; undefined when there is none or it
  // couldn't be read.
  published: string | undefined;
  // Where an owner gets the newest version: the store's downloads for a paid plug-in, the
  // plug-in's own page for a free one.
  update: { href: string; text: string; external: boolean };
}

// Not subscribed: following a version link on the page changes the fragment, not the note.
const unsubscribe = (): void => {
  // Nothing was subscribed.
};
const noSubscription = () => unsubscribe;
const readFragment = (): string => window.location.hash;
const serverFragment = (): string => "";

// The fragment is read here, in the browser, and nowhere else: it never reaches the server and
// is never put in a request. Rendered on the server as nothing, so without JavaScript, or with a
// fragment that isn't one of this page's versions, the page is unchanged.
const InstalledVersionNote = ({
  name,
  versions,
  published,
  update,
}: InstalledVersionNoteProps) => {
  const fragment = useSyncExternalStore(
    noSubscription,
    readFragment,
    serverFragment
  );
  const status = installedVersion(fragment, versions, published);
  const installed = status?.installed;
  useEffect(() => {
    const entry =
      installed === undefined
        ? null
        : document.querySelector<HTMLElement>(
            `#${CSS.escape(versionAnchor(installed))}`
          );
    if (entry !== null) {
      entry.dataset.installed = "";
    }
    return () => {
      if (entry !== null) {
        delete entry.dataset.installed;
      }
    };
  }, [installed]);

  if (status === null) {
    return null;
  }
  if (status.kind === "current") {
    return (
      <p className="changelog-installed">
        {name} {status.installed} is the current version.
      </p>
    );
  }
  return (
    <p className="changelog-installed">
      {name} {status.latest} is available; you have{" "}
      <a href={`#${versionAnchor(status.installed)}`}>{status.installed}</a>.{" "}
      {update.external ? (
        <a href={update.href}>{update.text}</a>
      ) : (
        <Link href={update.href}>{update.text}</Link>
      )}
    </p>
  );
};

export default InstalledVersionNote;
