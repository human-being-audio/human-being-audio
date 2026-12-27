"""Check once a day that the store can sell what studio.json says it sells, and deliver it.

    store_watch.py [--issue]

Checks two views of the store against studio.json and POLAR_BENEFITS, the benefit ids releases
deliver to:
- The live site's /api/store (web/server/store-status.ts): Vercel's POLAR_PRODUCT_IDS names a Polar
  product for every paid product and the All Plugins edition on sale, Polar still accepts the site's
  token, and each product is live, sold once at studio.json's price, grants the benefit
  POLAR_BENEFITS names for it and offers the email list's checkbox at checkout, not required.
- Polar, through the release token store.py uses (POLAR_ACCESS_TOKEN, POLAR_SERVER, POLAR_BENEFITS):
  every benefit lists files a buyer can download, each uploaded and not flagged as malicious.
Polar's API doesn't say when a token expires, so POLAR_TOKEN_EXPIRY, a JSON object mapping each
token's name to the YYYY-MM-DD date it expires, warns 14 days ahead when it is set.

Prints what needs attention and exits 1 if anything does. --issue also opens, updates or closes
the repository's one store-watch issue with gh (GH_TOKEN, GH_REPO). Standard library only.
"""

from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import os
import subprocess
import sys
import time
from collections.abc import Callable, Mapping, Sequence
from typing import BinaryIO, Protocol, TypeVar

import bundle
import release
import store

_T = TypeVar("_T")


class UrlOpener(Protocol):
    def __call__(
        self,
        method: str,
        url: str,
        headers: dict[str, str],
        body: bytes | BinaryIO | None,
        timeout: float = ...,
    ) -> tuple[int, Mapping[str, str], bytes]: ...


class GhRunner(Protocol):
    def __call__(self, *args: str) -> str: ...


WARN_DAYS = 14
# The checks' share of the job's time (store-watch.yml's timeout-minutes, which test_store_watch.py
# holds to leave room for filing the issue), and the longest one request may take.
BUDGET_SECONDS = 300
REQUEST_SECONDS = 30
ISSUE_TITLE = "Store watch: the store needs attention"
STATUS_PATH = "/api/store"
SITE_TOKEN = (
    "Create an organization access token in Polar with checkouts:write and products:read, set it as "
    "POLAR_ACCESS_TOKEN in Vercel's Production environment and redeploy."
)
RELEASE_TOKEN = (
    "Create an organization access token in Polar with files:write, benefits:read and benefits:write, "
    "and set it as POLAR_ACCESS_TOKEN in the release environment "
    "(gh secret set POLAR_ACCESS_TOKEN --env release)."
)
RERUN = (
    "Run **Store watch** again once it is fixed (`gh workflow run store-watch.yml --ref main`); "
    "it closes this issue when every check passes."
)


def expected_keys() -> list[str]:
    """Every store key the site sells: each sold product's slug and the edition on sale, none while the site lists no
    paid product (catalog.paid_listed)."""
    return benefit_keys() if release.catalog.paid_listed() else []


def benefit_keys() -> list[str]:
    """Every store key a release or a bundle delivers to: each sold product's slug and the edition on sale, listed on
    the site or not."""
    return [slug for slug, settings in release.PRODUCTS.items() if release.catalog.is_sold(settings)] + [
        release.edition_key(release.EDITION)
    ]


def name_of(key: str) -> str:
    if key in release.PRODUCTS:
        return release.PRODUCTS[key]["name"]
    match = store.EDITION_KEY.fullmatch(key)
    return bundle.title(int(match[1])) if match else key


def price_of(key: str) -> int:
    return release.PRODUCTS[key]["price"] if key in release.PRODUCTS else release.STUDIO["store"]["bundle"]["price"]


def benefit_hash(benefit_id: str) -> str:
    """How /api/store names a benefit without publishing its id."""
    return hashlib.sha256(benefit_id.encode()).hexdigest()


def price_problem(product: Mapping[str, object], dollars: int) -> str | None:
    """What is wrong with a product's price in Polar, or None when it sells once for `dollars`."""
    currency = release.STUDIO["store"]["currency"]
    if product["is_recurring"]:
        return "is a subscription in Polar, but it sells once"
    raw_prices = product["prices"]
    if not isinstance(raw_prices, list):
        raise TypeError("product prices must be a list")
    prices = [
        price
        for price in raw_prices
        if isinstance(price, Mapping) and not price["is_archived"] and str(price["price_currency"]).upper() == currency
    ]
    if not prices:
        return f"has no {currency} price in Polar"
    for price in prices:
        if price["amount_type"] != "fixed":
            return f"has a {price['amount_type']} {currency} price in Polar, not a fixed one of {dollars} {currency}"
        amount = price["price_amount"]
        if not isinstance(amount, (int, float)) or amount != dollars * 100:
            shown = f"{amount / 100:.2f}" if isinstance(amount, (int, float)) else str(amount)
            return f"costs {shown} {currency} in Polar, but studio.json and the site say {dollars} {currency}"
    return None


def opt_in_problem(fields: Sequence[Mapping[str, object]]) -> str | None:
    """What keeps a product's checkout from offering the email list's checkbox, unticked and free to
    leave so, or None. `fields` is the product's checkout fields as /api/store gives them."""
    slug = store.OPT_IN_FIELD
    where = "In Polar, edit the product and under Checkout Page → Checkout Fields"
    field = next((field for field in fields if field["slug"] == slug), None)
    if field is None:
        return (
            f"doesn't offer the `{slug}` checkbox at checkout, so its buyers are never asked to join the email "
            f"list. {where} add `{slug}` and leave Required off"
        )
    if field["type"] != "checkbox":
        return (
            f"has `{slug}` at checkout as a {field['type']} field, not a checkbox, so the site adds none of its "
            f"buyers to the email list. In Polar, under Settings → Custom Fields, make `{slug}` a Checkbox field "
            '(factory/release/README.md, "Email list", step 5)'
        )
    if field["required"]:
        return (
            f"requires the `{slug}` checkbox at checkout, so nobody can pay without joining the email list. "
            f"{where} turn Required off for `{slug}`"
        )
    return None


def site_problems(
    site: Mapping[str, object],
    mapping: Mapping[str, str],
    server: str,
    keys: Sequence[str] | None = None,
) -> list[str]:
    """What /api/store's answer says needs attention, judged against studio.json and POLAR_BENEFITS."""
    problems: list[str] = []
    if site.get("server") != server:
        problems.append(
            f"The site sells from Polar's {site.get('server')} store, but releases deliver to its "
            f"{server} store (POLAR_SERVER in the release environment). Set POLAR_SERVER the same in "
            "Vercel and GitHub."
        )
    answer = site.get("polar")
    if not site.get("token"):
        problems.append("The site has no POLAR_ACCESS_TOKEN, so it sells nothing. " + SITE_TOKEN)
    elif answer == 401:
        problems.append(
            "Polar refused the site's token (401): it expired or was revoked, so every Buy click fails. " + SITE_TOKEN
        )
    elif answer == 403:
        problems.append(
            "The site's Polar token can't read products (403), so the watch can't check what the site "
            "sells. " + SITE_TOKEN
        )
    elif answer == 429:
        problems.append(
            "Polar was turning the site's requests away (429, too many of them), so the watch couldn't check "
            "what the site sells. That is not a fault in the store."
        )
    elif answer == 0:
        problems.append("Polar didn't answer the site's product read in time.")
    elif answer not in (None, 200):
        problems.append(f"Polar answered the site's product read with {answer}.")
    items = store._opt_dict(site, "items")
    unread_fields = False
    unread_names = False
    for key in keys or expected_keys():
        name, raw_item = name_of(key), items.get(key)
        item = raw_item if isinstance(raw_item, Mapping) else None
        if item is None:
            problems.append(f"{name}: the site doesn't offer it. Its deployment may be older than studio.json.")
        elif not item.get("configured"):
            problems.append(
                f"{name}: Vercel's POLAR_PRODUCT_IDS has no product for `{key}`, so its page says the "
                "store isn't open yet. Add its Polar product id there and redeploy."
            )
        elif answer != 200:
            continue
        elif not isinstance(item.get("product"), Mapping):
            problems.append(
                f"{name}: Polar has no product with the id POLAR_PRODUCT_IDS gives `{key}` in Vercel "
                "(deleted, or from the other store), so every Buy click fails."
            )
        else:
            product = item["product"]
            assert isinstance(product, Mapping)
            if product["is_archived"]:
                problems.append(
                    f"{name}: the Polar product the site sells is archived, so every Buy click fails. "
                    "Unarchive it, or point POLAR_PRODUCT_IDS at its live product."
                )
            if wrong := price_problem(product, price_of(key)):
                problems.append(f"{name}: the Polar product the site sells {wrong}.")
            benefit_id = mapping.get(key)
            product_benefits = product["benefits"]
            if (
                benefit_id
                and isinstance(product_benefits, (list, set, tuple))
                and benefit_hash(benefit_id) not in product_benefits
            ):
                problems.append(
                    f"{name}: the Polar product the site sells doesn't grant the benefit POLAR_BENEFITS "
                    "names for it, so its buyers don't get the installers releases deliver there. "
                    "Give the product that benefit, or fix POLAR_BENEFITS or POLAR_PRODUCT_IDS."
                )
            if "checkout_fields" not in product:
                unread_fields = True
            elif wrong := opt_in_problem(store._opt_list(product, "checkout_fields")):
                problems.append(f"{name}: the Polar product the site sells {wrong}.")
            if "name" not in product:
                unread_names = True
            elif product["name"] != name:
                problems.append(
                    f"{name}: the Polar product the site sells is named “{product['name']}”, not "
                    f"“{name}” as studio.json says. Rename it in Polar so buyers see the same name."
                )
    if unread_fields:
        problems.append(
            "The site doesn't say which checkout fields its Polar products have, so the watch can't "
            f"check that each checkout offers the `{store.OPT_IN_FIELD}` checkbox. Its deployment may be "
            "older than the watch: redeploy the site from main."
        )
    if unread_names:
        problems.append(
            "The site doesn't say what its Polar products are named, so the watch can't compare them "
            "with studio.json. Its deployment may be older than the watch: redeploy the site from main."
        )
    return problems


def benefit_problems(polar: store.Polar, mapping: Mapping[str, str], keys: Sequence[str] | None = None) -> list[str]:
    """What needs attention in each benefit POLAR_BENEFITS names, read with the release token."""
    keys = keys or benefit_keys()
    problems: list[str] = []
    for key in keys:
        if mapping.get(key):
            continue
        former = next((old for old in release.former_slugs(key) if mapping.get(old)), None)
        problems.append(
            f"{name_of(key)}: POLAR_BENEFITS in the release environment has no benefit for `{key}`, so "
            "releases can't deliver it to the store."
            + (f" It still has one under its former slug `{former}`: rename that key." if former else "")
        )
    for key in [*keys, *sorted(set(mapping) - set(keys))]:
        name, benefit_id = name_of(key), mapping.get(key)
        if not benefit_id:
            continue
        try:
            problems += files_problems(polar, name, key, benefit_id)
        except store.PolarError as error:
            if error.status in (401, 403):
                return [
                    *problems,
                    f"Polar refused the release token ({error.status}), so the next paid release "
                    "can't reach the store and the watch can't check its files. " + RELEASE_TOKEN,
                ]
            problems.append(
                f"{name}: Polar can't read the benefit POLAR_BENEFITS names for `{key}` ({plainly(error)})."
            )
        except OutOfTime as error:
            return [*problems, f"{name}: the watch didn't check its benefit or any after it: {error}."]
        except (OSError, ValueError) as error:
            problems.append(
                f"{name}: Polar didn't answer for the benefit POLAR_BENEFITS names for `{key}` ({plainly(error)})."
            )
    return problems


def files_problems(polar: store.Polar, name: str, key: str, benefit_id: str) -> list[str]:
    """What keeps a buyer from downloading one benefit's files."""
    benefit = polar.call("GET", f"/benefits/{benefit_id}")
    if benefit.get("is_deleted"):
        return [f"{name}: the benefit POLAR_BENEFITS names for `{key}` is deleted in Polar."]
    if benefit.get("type") != "downloadables":
        return [
            (
                f"{name}: the benefit POLAR_BENEFITS names for `{key}` is {benefit.get('type')!r}, "
                "not a File Downloads benefit."
            )
        ]
    properties = store._opt_dict(benefit, "properties")
    archived = store._opt_dict(properties, "archived")
    raw_files = properties.get("files")
    file_list = [str(f) for f in raw_files] if isinstance(raw_files, list) else []
    active = [file_id for file_id in file_list if not archived.get(file_id)]
    if not active:
        return [f"{name}: its benefit lists no file a buyer can download."]
    records = polar.files(active)
    problems: list[str] = []
    if unknown := sum(file_id not in records for file_id in active):
        problems.append(f"{name}: its benefit lists {unknown} file{'s' * (unknown != 1)} Polar has no record of.")
    for record in (records[file_id] for file_id in active if file_id in records):
        if not record.get("is_uploaded"):
            problems.append(
                f"{name}: {record['name']} never finished uploading, so buyers can't download it. Deliver it again."
            )
        elif flagged := store._opt_str(record, "flagged_malicious_at"):
            problems.append(
                f"{name}: Polar flagged {record['name']} as malicious on {flagged[:10]}, so buyers can't download it."
            )
    return problems


def expiry_problems(record: str, today: datetime.date) -> list[str]:
    """The tokens POLAR_TOKEN_EXPIRY says expire within WARN_DAYS of today, or already have."""
    try:
        parsed: object = json.loads(record)
        if not isinstance(parsed, dict):
            raise AttributeError("not a JSON object")
        dates = {str(name): datetime.date.fromisoformat(day) for name, day in parsed.items()}
    except (AttributeError, TypeError, ValueError) as error:
        return [f"POLAR_TOKEN_EXPIRY isn't a JSON object of token names and YYYY-MM-DD dates: {error}"]
    problems: list[str] = []
    for name, day in sorted(dates.items(), key=lambda entry: entry[1]):
        left = (day - today).days
        when = (
            f"expired on {day}"
            if left < 0
            else "expires today"
            if left == 0
            else f"expires on {day}, in {left} day{'s' * (left != 1)}"
        )
        if left <= WARN_DAYS:
            problems.append(
                f"The Polar token “{name}” {when}. Create one with the same scopes, put it where this "
                "one is, and record its expiry date in POLAR_TOKEN_EXPIRY."
            )
    return problems


class OutOfTime(TimeoutError):
    """The watch's time is up: what it hasn't checked is reported, with time left to file the issue."""


class Patience:
    """Sends a request (as store.Polar's `send`) and tries it again after a pause when the network
    fails, the server errs or it asks for fewer requests (429), so a passing blip doesn't open an
    issue. Every request and pause fits in one budget, so an outage that hangs each request still
    leaves the job time to file the issue."""

    def __init__(
        self,
        urlopen: UrlOpener = store.Polar._urlopen,
        budget: float = BUDGET_SECONDS,
        tries: int = 3,
        pause: float = 20,
        clock: Callable[[], float] = time.monotonic,
        sleep: Callable[[float], None] = time.sleep,
    ) -> None:
        if tries < 1:
            raise ValueError(f"tries must be at least 1, got {tries}")
        self.urlopen, self.budget, self.tries, self.pause = urlopen, budget, tries, pause
        self.clock, self.sleep = clock, sleep
        self.deadline = clock() + budget

    def timeout(self) -> float:
        left = self.deadline - self.clock()
        if left <= 0:
            raise OutOfTime(f"the watch's {self.budget} seconds ran out")
        return min(REQUEST_SECONDS, left)

    def room(self) -> bool:
        return self.deadline - self.clock() > self.pause

    def again(self, attempt: Callable[[], _T], passing: Callable[[_T], bool]) -> _T:
        """attempt()'s result, tried again while it raises OSError or passing(result) says it failed in a
        way that may pass, at most `tries` times and only while the budget has room for another try."""
        for left in reversed(range(self.tries)):
            try:
                result = attempt()
            except OutOfTime:
                raise
            except OSError:
                if not left or not self.room():
                    raise
            else:
                if not left or not passing(result) or not self.room():
                    return result
            self.sleep(self.pause)
        raise AssertionError("unreachable: tries >= 1")

    def once(
        self,
        method: str,
        url: str,
        headers: dict[str, str],
        body: bytes | BinaryIO | None,
    ) -> tuple[int, Mapping[str, str], bytes]:
        return self.urlopen(method, url, headers, body, self.timeout())

    def __call__(
        self,
        method: str,
        url: str,
        headers: dict[str, str],
        body: bytes | BinaryIO | None,
    ) -> tuple[int, Mapping[str, str], bytes]:
        return self.again(
            lambda: self.once(method, url, headers, body), lambda answer: answer[0] == 429 or answer[0] >= 500
        )


def polar_blip(site: Mapping[str, object]) -> bool:
    """Whether the site's answer says Polar failed in a way that may pass: no answer, or a server error.
    A refused token is not retried: it won't pass. Nor is a 429: the site keeps that answer for a minute,
    longer than the watch waits, so it would only be read again."""
    answer = site.get("polar")
    return answer == 0 or (isinstance(answer, int) and answer >= 500)


class Answered(RuntimeError):
    """The site answered with a status other than 200."""

    def __init__(self, status: int) -> None:
        super().__init__(f"it answered {status}")
        self.status = status


def plainly(error: Exception) -> str:
    """An error as the repository's public issue and log may show it: the status a server answered,
    or the kind of failure. Never an error's own words, which can carry Polar's ids and answers."""
    if isinstance(error, (store.PolarError, Answered)):
        return f"answered {error.status}"
    return str(error) if isinstance(error, OutOfTime) else type(error).__name__


def report(problems: Sequence[str]) -> str:
    """The issue's body: what needs attention, the same text for the same problems."""
    return (
        "\n".join(
            [
                "The daily store watch found something that needs attention:",
                "",
                *(f"- {problem}" for problem in problems),
                "",
                RERUN,
            ]
        )
        + "\n"
    )


def gh(*args: str) -> str:
    done = subprocess.run(["gh", *args], check=False, capture_output=True, text=True)
    if done.returncode:
        raise RuntimeError(f"gh {args[0]} {args[1]} failed: {done.stderr.strip()}")
    return done.stdout


def file_issue(body: str | None, run_url: str, run: GhRunner = gh) -> None:
    """Keep one open issue whose body is what needs attention now: open it, update it and comment when
    the problems change (and so notify), close it when `body` is None because every check passes."""
    issues = json.loads(run("issue", "list", "--state", "open", "--limit", "1000", "--json", "number,title,body"))
    issue = next((issue for issue in issues if issue["title"] == ISSUE_TITLE), None)
    if body is None:
        if issue:
            run("issue", "close", str(issue["number"]), "--comment", f"Every store check passes again: {run_url}")
        return
    if issue is None:
        run("issue", "create", "--title", ISSUE_TITLE, "--body", body)
    elif issue["body"].strip() != body.strip():
        # The comment notifies and the body records what was notified, so a comment that fails is sent by the next run.
        run("issue", "comment", str(issue["number"]), "--body", f"What needs attention changed: {run_url}")
        run("issue", "edit", str(issue["number"]), "--body", body)


def watch(env: Mapping[str, str], patience: Patience, today: datetime.date) -> tuple[list[str], list[str]]:
    """Every problem the watch finds, and the notes that don't fail it. `patience` sends every request."""
    try:
        server = store.server_name(env.get("POLAR_SERVER"))
    except ValueError as error:
        return [str(error)], []
    problems: list[str] = []
    notes: list[str] = []
    mapping: dict[str, str] = {}
    try:
        raw_mapping: object = json.loads(env.get("POLAR_BENEFITS") or "{}")
        if not isinstance(raw_mapping, dict):
            raise ValueError("not a JSON object")
        mapping = {str(k): str(v) for k, v in raw_mapping.items() if v is not None}
    except ValueError as error:
        problems.append(f"POLAR_BENEFITS in the release environment can't be read: {error}")
    retired = sorted(set(mapping) & set(release.catalog.archive()))
    notes += [
        f"POLAR_BENEFITS still names `{key}`, which is retired, so the watch leaves its benefit alone: remove "
        "the key from the release environment's POLAR_BENEFITS (factory/release/README.md, \"Retire a "
        'product").'
        for key in retired
    ]
    mapping = {key: value for key, value in mapping.items() if key not in retired}
    if not release.catalog.paid_listed():
        notes.append(
            f"The site lists no paid plug-in ({release.catalog.LISTING}), so the watch expects it to sell "
            "nothing; it still checks every benefit POLAR_BENEFITS names."
        )
    url = release.STUDIO["website"].rstrip("/") + STATUS_PATH
    try:
        # One retry loop covers network errors, 5xx site responses and Polar blips without nesting tries.
        def fetch_site() -> tuple[int, dict[str, object] | None]:
            status, _, data = patience.once(
                "GET", url, {"Accept": "application/json", "User-Agent": store.USER_AGENT}, None
            )
            if status != 200:
                return status, None
            parsed: object = json.loads(data)
            if not isinstance(parsed, dict):
                raise ValueError("site store status is not a JSON object")
            return status, {str(k): v for k, v in parsed.items()}

        status, site = patience.again(
            fetch_site,
            lambda answer: answer[0] >= 500 or (answer[0] == 200 and answer[1] is not None and polar_blip(answer[1])),
        )
        if status != 200 or site is None:
            raise Answered(status)
        problems += site_problems(site, mapping, server)
    except (OSError, RuntimeError, ValueError, KeyError, TypeError) as error:
        problems.append(f"The site's store status at {url} can't be read ({plainly(error)}).")
    if env.get("POLAR_ACCESS_TOKEN"):
        problems += benefit_problems(store.Polar(env["POLAR_ACCESS_TOKEN"], server, patience), mapping)
    else:
        problems.append("The release environment has no POLAR_ACCESS_TOKEN. " + RELEASE_TOKEN)
    if env.get("POLAR_TOKEN_EXPIRY"):
        problems += expiry_problems(env["POLAR_TOKEN_EXPIRY"], today)
    else:
        notes.append(
            "Token expiry isn't watched: Polar's API doesn't say when a token expires. Record each token's "
            "expiry date in the release environment's POLAR_TOKEN_EXPIRY variable to be warned "
            f"{WARN_DAYS} days ahead."
        )
    return problems, notes


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--issue", action="store_true", help="open, update or close the store-watch issue")
    args = parser.parse_args(argv)
    today = datetime.datetime.now(datetime.timezone.utc).date()
    problems, notes = watch(os.environ, Patience(), today)
    text = report(problems) if problems else "Every store check passes.\n"
    text += "".join(f"\n{note}\n" for note in notes)
    print(text)
    if summary := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(summary, "a") as stream:
            stream.write(text)
    for problem in problems:
        print("::error::" + problem.replace("\n", " "))
    if args.issue:
        run_url = (
            f"{os.environ.get('GITHUB_SERVER_URL')}/{os.environ.get('GITHUB_REPOSITORY')}"
            f"/actions/runs/{os.environ.get('GITHUB_RUN_ID')}"
        )
        file_issue(report(problems) if problems else None, run_url)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
