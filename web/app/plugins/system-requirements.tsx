import type { Product } from "../../lib/catalog.ts";
import type { KnownIssue } from "../../lib/known-issues.ts";
import { KNOWN_ISSUES_URL } from "../../lib/known-issues.ts";
import {
  notOffered,
  PRO_TOOLS_TEST,
  PLATFORM_NAMES,
  requirementsFor,
  testedHosts,
} from "../../lib/requirements.ts";

export interface SystemRequirementsProps {
  readonly product: Pick<Product, "name" | "slug">;
  readonly knownIssues: KnownIssue[] | null;
  readonly aax?: boolean;
}

// Placed inside "Install and verify" so the hero reaches the demo film and screenshots without a
// repeated wall of compatibility text. Platform tabs use native radio inputs and :has(:checked),
// so switching OS requires no JavaScript and causes zero layout shift.
const SystemRequirements = ({
  product,
  knownIssues,
  aax = false,
}: SystemRequirementsProps) => {
  const requirements = requirementsFor(product, aax);
  const hosts = testedHosts(product);
  if (aax) {
    hosts.push(PRO_TOOLS_TEST);
  }
  const groupName = `requirements-platform-${product.slug}`;
  return (
    <section
      aria-labelledby="requirements-title"
      className="requirements"
      id="requirements"
    >
      <div className="requirements__head">
        <h3 className="requirements__title" id="requirements-title">
          System requirements
        </h3>
        <fieldset className="requirements__tabs">
          <legend>Operating system</legend>
          {requirements.map(({ platform }, index) => (
            <label className="chip requirements__tab" key={platform}>
              <input
                defaultChecked={index === 0}
                name={groupName}
                type="radio"
                value={platform}
              />
              {PLATFORM_NAMES[platform]}
            </label>
          ))}
        </fieldset>
      </div>

      <div className="requirements__panels">
        {requirements.map(({ platform, system, details }) => (
          <div
            className="requirements__panel"
            data-platform={platform}
            key={platform}
          >
            <p className="requirements__system">{system}</p>
            {/* oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver */}
            <ul className="requirements__bullets" role="list">
              {details.map((detail) => (
                <li key={detail}>{detail}</li>
              ))}
            </ul>
          </div>
        ))}
      </div>

      <dl className="requirements__meta">
        <div>
          <dt>Not offered</dt>
          <dd>{notOffered(aax)}</dd>
        </div>
        <div>
          <dt>Known issues</dt>
          <dd>
            {knownIssues !== null && knownIssues.length === 0 && (
              <>None open. </>
            )}
            {knownIssues !== null && knownIssues.length > 0 && (
              // oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver
              <ul className="requirements__issues" role="list">
                {knownIssues.map((issue) => (
                  <li key={issue.url}>
                    <a href={issue.url}>{issue.title} ↗</a>
                  </li>
                ))}
              </ul>
            )}
            <a href={KNOWN_ISSUES_URL}>All known issues on GitHub ↗</a>
          </dd>
        </div>
      </dl>

      <details className="requirements__details">
        <summary>Testing and host verification</summary>
        <p>{hosts.join(". ")}.</p>
      </details>
    </section>
  );
};

export default SystemRequirements;
