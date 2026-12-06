import type { Product } from "../../lib/catalog.ts";
import { STUDIO } from "../../lib/catalog.ts";
import type { KnownIssue } from "../../lib/known-issues.ts";
import { KNOWN_ISSUES_URL } from "../../lib/known-issues.ts";
import {
  NOT_OFFERED,
  REQUIREMENTS,
  testedHosts,
} from "../../lib/requirements.ts";

const companionsOf = (product: Pick<Product, "slug">): string[] => {
  const entry = STUDIO.products[product.slug];
  return "companions" in entry
    ? Object.values(entry.companions).map((companion) => companion.name)
    : [];
};

export interface SystemRequirementsProps {
  product: Pick<Product, "name" | "slug">;
  knownIssues: KnownIssue[] | null;
}

// Beside the offer, so a buyer reads what the installers run on before paying for them.
const SystemRequirements = ({
  product,
  knownIssues,
}: SystemRequirementsProps) => {
  const companions = companionsOf(product);
  return (
    <section
      aria-labelledby="requirements-title"
      className="requirements"
      id="requirements"
    >
      <h2 className="requirements__title" id="requirements-title">
        System requirements
      </h2>
      <dl className="requirements__list">
        {REQUIREMENTS.map(({ platform, system, details }) => (
          <div data-platform={platform} key={platform}>
            <dt>{system}</dt>
            <dd>{details.join(" · ")}</dd>
          </div>
        ))}
        <div>
          <dt>Not offered</dt>
          <dd>{NOT_OFFERED}</dd>
        </div>
        {companions.length > 0 && (
          <div>
            <dt>Installs with it</dt>
            <dd>
              {new Intl.ListFormat("en").format(companions)}, as a plug-in only
            </dd>
          </div>
        )}
        <div>
          <dt>Tested with</dt>
          <dd>{testedHosts(product).join(". ")}.</dd>
        </div>
        <div>
          <dt>Known issues</dt>
          <dd>
            {knownIssues !== null && knownIssues.length === 0 && (
              <>None open. </>
            )}
            {knownIssues !== null && knownIssues.length > 0 && (
              // oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver
              <ul role="list">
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
    </section>
  );
};

export default SystemRequirements;
