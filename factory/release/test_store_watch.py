import copy
import datetime
import json
import unittest
import urllib.parse
from pathlib import Path
from unittest import mock

import release
import store
import store_watch

FIXTURES = Path(__file__).with_name("fixtures") / "store"
TODAY = datetime.date(2026, 12, 5)


def recorded(name):
    return json.loads((FIXTURES / name).read_text())


# The site's answer in site.json is what web/tests/store-status.test.ts gets from /api/store for
# Polar's recorded products: Cutline live, Lineage archived, the edition live, Tract Form unconfigured.
# Cutline's checkout offers the email list's checkbox, Lineage's lacks it and the edition's requires it.
SITE = recorded("site.json")
KEYS = list(SITE["items"])
PRODUCTS = recorded("polar-products.json")["items"]
MAPPING = {
    "cutline": PRODUCTS[0]["benefits"][0]["id"],
    "subprint": PRODUCTS[1]["benefits"][0]["id"],
    "tract-form": "4c2a63a7-8222-43a4-82b1-31081ef06c09",
    "edition-2027": PRODUCTS[2]["benefits"][0]["id"],
}
BENEFIT = recorded("polar-benefit.json")
FILES = {record["id"]: record for record in recorded("polar-files.json")["items"]}
SITE_URL = release.STUDIO["website"] + store_watch.STATUS_PATH


def healthy(keys=KEYS, mapping=MAPPING):
    """The site's answer when every key sells, live at its price and granting its benefit."""
    cutline = SITE["items"]["cutline"]["product"]
    items = {}
    for key in keys:
        product = copy.deepcopy(cutline)
        product["name"] = store_watch.name_of(key)
        product["prices"][0]["price_amount"] = store_watch.price_of(key) * 100
        product["benefits"] = [store_watch.benefit_hash(mapping[key])]
        items[key] = {"configured": True, "product": product}
    return dict(SITE, items=items)


def selling(test):
    """Runs `test` with the site listing its paid products, as the store runs once it sells them."""
    patch = mock.patch.object(release.catalog, "paid_listed", return_value=True)
    patch.start()
    test.addCleanup(patch.stop)


class FakeStore:
    """Answers like the live site's /api/store and Polar's benefits and files endpoints."""

    def __init__(self, site=None, benefits=None, files=None, status=200):
        self.site = site
        self.benefits = benefits or {}
        self.files = FILES if files is None else files
        self.status = status
        self.requests = []

    def __call__(self, method, url, headers, body, timeout=None):
        self.requests.append((method, url, headers))
        if url == SITE_URL:
            return (200, {}, json.dumps(self.site).encode()) if self.site else (404, {}, b"not found")
        if self.status != 200:
            return self.status, {}, b'{"error": "Unauthorized"}'
        path = url.split("/v1", 1)[1]
        if path.startswith("/benefits/"):
            benefit = self.benefits.get(path.split("/")[2])
            if benefit is None:
                return 404, {}, b'{"error": "ResourceNotFound", "detail": "Not found"}'
            return 200, {}, json.dumps(benefit).encode()
        if path.startswith("/files/?"):
            ids = urllib.parse.parse_qs(path.split("?", 1)[1])["ids"]
            items = [self.files[file_id] for file_id in ids if file_id in self.files]
            return (
                200,
                {},
                json.dumps({"items": items, "pagination": {"total_count": len(items), "max_page": 1}}).encode(),
            )
        return 404, {}, b"not found"


def polar(fake):
    return store.Polar("polar_oat_test", "production", fake)


class SiteTests(unittest.TestCase):
    def setUp(self):
        selling(self)

    def judge(self, site, mapping=MAPPING, server="production"):
        return store_watch.site_problems(site, mapping, server, KEYS)

    def test_the_recorded_answer_flags_the_archived_and_the_unconfigured_product(self):
        subprint, unasked, renamed, tract_form, required = self.judge(SITE)
        self.assertRegex(subprint, r"^Subprint: the Polar product the site sells is archived")
        self.assertRegex(unasked, r"^Subprint: .* doesn't offer the `email-updates` checkbox at checkout")
        self.assertRegex(renamed, r"^Subprint: the Polar product the site sells is named “Lineage”, not “Subprint”")
        self.assertRegex(tract_form, r"^Tract Form: Vercel's POLAR_PRODUCT_IDS has no product for `tract-form`")
        self.assertRegex(required, r"^All Plugins 2027: .* requires the `email-updates` checkbox at checkout")

    def test_a_store_that_sells_everything_as_studio_json_says_passes(self):
        self.assertEqual(self.judge(healthy()), [])

    def test_the_watch_expects_only_released_paid_products_and_the_edition_on_sale(self):
        paid = [
            slug
            for slug, settings in release.PRODUCTS.items()
            if "stage" not in settings and settings["tier"] == "paid"
        ]
        with mock.patch.dict(release.PRODUCTS, {"preview": {"stage": "development", "tier": "paid"}}):
            self.assertEqual(store_watch.expected_keys(), [*paid, f"edition-{release.EDITION}"])
        self.assertEqual(store_watch.name_of(f"edition-{release.EDITION}"), f"All Plugins {release.EDITION}")
        self.assertEqual(store_watch.price_of(f"edition-{release.EDITION}"), release.STUDIO["store"]["bundle"]["price"])

    def test_a_price_that_drifted_from_studio_json(self):
        site = healthy()
        site["items"]["cutline"]["product"]["prices"][0]["price_amount"] = 2900
        (problem,) = self.judge(site)
        self.assertEqual(
            problem,
            "Cutline: the Polar product the site sells costs 29.00 USD in Polar, but "
            "studio.json and the site say 19 USD.",
        )

    def test_a_price_that_isnt_one_fixed_payment_in_the_store_currency(self):
        cases = {
            "is a subscription": {"is_recurring": True},
            "has no USD price": {
                "prices": [dict(SITE["items"]["cutline"]["product"]["prices"][0], price_currency="eur")]
            },
            "has a custom USD price": {
                "prices": [{"amount_type": "custom", "price_currency": "usd", "is_archived": False}]
            },
        }
        for expected, change in cases.items():
            with self.subTest(expected):
                site = healthy()
                site["items"]["cutline"]["product"].update(change)
                (problem,) = self.judge(site)
                self.assertIn(expected, problem)

    def test_an_archived_price_is_not_what_buyers_pay(self):
        site = healthy()
        prices = site["items"]["cutline"]["product"]["prices"]
        prices.insert(0, dict(prices[0], price_amount=900, is_archived=True))
        self.assertEqual(self.judge(site), [])

    def test_a_product_that_grants_another_benefit_than_releases_deliver_to(self):
        (problem,) = self.judge(healthy(), dict(MAPPING, cutline=MAPPING["subprint"]))
        self.assertRegex(problem, r"^Cutline: .* doesn't grant the benefit POLAR_BENEFITS names for it")

    def test_a_checkout_that_offers_the_email_lists_checkbox_unrequired_passes(self):
        fields = SITE["items"]["cutline"]["product"]["checkout_fields"]
        self.assertEqual(fields, [{"slug": store.OPT_IN_FIELD, "type": "checkbox", "required": False}])
        site = healthy()
        site["items"]["cutline"]["product"]["checkout_fields"].insert(
            0, {"slug": "vat-number", "type": "text", "required": True}
        )
        self.assertEqual(self.judge(site), [])

    def test_a_checkout_without_the_email_lists_checkbox(self):
        site = healthy()
        site["items"]["cutline"]["product"]["checkout_fields"] = [
            {"slug": "terms", "type": "checkbox", "required": True}
        ]
        (problem,) = self.judge(site)
        self.assertEqual(
            problem,
            "Cutline: the Polar product the site sells doesn't offer the `email-updates` "
            "checkbox at checkout, so its buyers are never asked to join the email list. In "
            "Polar, edit the product and under Checkout Page → Checkout Fields add "
            "`email-updates` and leave Required off.",
        )

    def test_a_checkout_that_requires_the_email_lists_checkbox(self):
        site = healthy()
        site["items"]["edition-2027"]["product"]["checkout_fields"][0]["required"] = True
        (problem,) = self.judge(site)
        self.assertEqual(
            problem,
            "All Plugins 2027: the Polar product the site sells requires the `email-updates` "
            "checkbox at checkout, so nobody can pay without joining the email list. In Polar, "
            "edit the product and under Checkout Page → Checkout Fields turn Required off for "
            "`email-updates`.",
        )

    def test_an_email_list_field_that_isnt_a_checkbox(self):
        site = healthy()
        site["items"]["cutline"]["product"]["checkout_fields"][0]["type"] = "text"
        (problem,) = self.judge(site)
        self.assertRegex(problem, r"^Cutline: .* has `email-updates` at checkout as a text field, not a checkbox")
        self.assertIn("make `email-updates` a Checkbox field", problem)

    def test_a_deployment_that_reports_no_checkout_fields_is_named_once(self):
        site = healthy()
        for item in site["items"].values():
            del item["product"]["checkout_fields"]
        (problem,) = self.judge(site)
        self.assertRegex(problem, r"^The site doesn't say which checkout fields its Polar products have")
        self.assertIn("redeploy the site from main", problem)

    def test_a_product_name_that_drifted_from_studio_json(self):
        site = healthy()
        site["items"]["cutline"]["product"]["name"] = "Cutline plug-in"
        (problem,) = self.judge(site)
        self.assertEqual(
            problem,
            "Cutline: the Polar product the site sells is named “Cutline plug-in”, not "
            "“Cutline” as studio.json says. Rename it in Polar so buyers see the same name.",
        )

    def test_a_deployment_that_reports_no_product_names_is_named_once(self):
        site = healthy()
        for item in site["items"].values():
            del item["product"]["name"]
        (problem,) = self.judge(site)
        self.assertRegex(problem, r"^The site doesn't say what its Polar products are named")
        self.assertIn("redeploy the site from main", problem)

    def test_a_product_polar_doesnt_have(self):
        site = healthy()
        site["items"]["cutline"]["product"] = None
        (problem,) = self.judge(site)
        self.assertIn("Polar has no product with the id POLAR_PRODUCT_IDS gives `cutline`", problem)

    def test_a_deployment_that_doesnt_offer_an_item(self):
        site = healthy()
        del site["items"]["edition-2027"]
        (problem,) = self.judge(site)
        self.assertRegex(problem, r"^All Plugins 2027: the site doesn't offer it")

    def test_the_site_and_the_releases_must_use_the_same_store(self):
        (problem,) = self.judge(healthy(), server="sandbox")
        self.assertIn(
            "The site sells from Polar's production store, but releases deliver to its sandbox store", problem
        )

    def test_a_token_polar_refuses_is_named_once_and_skips_the_products(self):
        cases = {
            401: "Polar refused the site's token (401)",
            403: "can't read products (403)",
            0: "didn't answer",
            502: "answered the site's product read with 502",
        }
        for answer, expected in cases.items():
            with self.subTest(answer=answer):
                site = dict(SITE, polar=answer, items=dict(SITE["items"]))
                problems = self.judge(site)
                self.assertIn(expected, problems[0])
                # Only the unconfigured product is named: Polar's answer about the others wasn't read.
                self.assertEqual(len(problems), 2)
                self.assertIn("tract-form", problems[1])

    def test_a_site_without_a_token_sells_nothing(self):
        problem, *rest = self.judge(dict(healthy(), token=False, polar=None))
        self.assertIn("The site has no POLAR_ACCESS_TOKEN", problem)
        self.assertEqual(rest, [])


class BenefitTests(unittest.TestCase):
    def setUp(self):
        self.benefit_id = BENEFIT["id"]
        self.mapping = {"cutline": self.benefit_id}

    def judge(self, fake, mapping=None):
        return store_watch.benefit_problems(polar(fake), mapping or self.mapping, ["cutline"])

    def test_the_recorded_benefit_lists_only_uploaded_clean_files(self):
        fake = FakeStore(benefits={self.benefit_id: BENEFIT})
        self.assertEqual(self.judge(fake), [])
        self.assertEqual(
            [url.split("/v1", 1)[1].split("?")[0] for _, url, _ in fake.requests],
            [f"/benefits/{self.benefit_id}", "/files/"],
        )
        method, _, headers = fake.requests[0]
        self.assertEqual((method, headers["Polar-Version"]), ("GET", release.STUDIO["store"]["polarVersion"]))

    def test_an_archived_file_is_not_checked(self):
        (old,) = (file_id for file_id, archived in BENEFIT["properties"]["archived"].items() if archived)
        files = dict(FILES, **{old: dict(FILES[old], is_uploaded=False)})
        self.assertEqual(self.judge(FakeStore(benefits={self.benefit_id: BENEFIT}, files=files)), [])

    def test_a_file_buyers_cant_download(self):
        mac, windows, linux = BENEFIT["properties"]["files"][2:]
        files = dict(
            FILES,
            **{
                mac: dict(FILES[mac], is_uploaded=False),
                windows: dict(FILES[windows], flagged_malicious_at="2026-12-04T03:11:20.000000Z"),
            },
        )
        del files[linux]
        unknown, unfinished, flagged = self.judge(FakeStore(benefits={self.benefit_id: BENEFIT}, files=files))
        self.assertEqual(
            unfinished,
            "Cutline: Cutline-1.1.0.pkg never finished uploading, so buyers can't download it. Deliver it again.",
        )
        self.assertEqual(
            flagged,
            "Cutline: Polar flagged Cutline-1.1.0-windows-x64.exe as malicious on 2026-12-04, "
            "so buyers can't download it.",
        )
        self.assertEqual(unknown, "Cutline: its benefit lists 1 file Polar has no record of.")

    def test_a_benefit_with_nothing_to_download(self):
        files = BENEFIT["properties"]["files"]
        emptied = copy.deepcopy(BENEFIT)
        emptied["properties"]["archived"] = dict.fromkeys(files, True)
        (problem,) = self.judge(FakeStore(benefits={self.benefit_id: emptied}))
        self.assertEqual(problem, "Cutline: its benefit lists no file a buyer can download.")

    def test_a_deleted_or_wrong_benefit(self):
        for change, expected in (
            ({"is_deleted": True}, "is deleted in Polar"),
            ({"type": "license_keys"}, "is 'license_keys', not a File Downloads benefit"),
        ):
            with self.subTest(expected):
                (problem,) = self.judge(FakeStore(benefits={self.benefit_id: dict(BENEFIT, **change)}))
                self.assertIn(expected, problem)

    def test_a_benefit_polar_doesnt_have_doesnt_stop_the_others(self):
        mapping = {"cutline": "0f9d4f1e-0b5a-4f58-9a43-0c41ad7f0e2b", "edition-2026": self.benefit_id}
        (problem,) = self.judge(FakeStore(benefits={self.benefit_id: BENEFIT}), mapping)
        self.assertRegex(
            problem, r"^Cutline: Polar can't read the benefit POLAR_BENEFITS names for `cutline` \(answered 404\)\.$"
        )

    def test_every_key_needs_a_benefit(self):
        (problem,) = store_watch.benefit_problems(polar(FakeStore()), {}, ["cutline"])
        self.assertEqual(
            problem,
            "Cutline: POLAR_BENEFITS in the release environment has no benefit for `cutline`, "
            "so releases can't deliver it to the store.",
        )

    def test_a_refused_release_token_is_named_once(self):
        mapping = {"cutline": self.benefit_id, "edition-2027": self.benefit_id}
        for status in (401, 403):
            with self.subTest(status=status):
                fake = FakeStore(benefits={self.benefit_id: BENEFIT}, status=status)
                (problem,) = store_watch.benefit_problems(polar(fake), mapping, ["cutline", "edition-2027"])
                self.assertIn(f"Polar refused the release token ({status})", problem)
                self.assertEqual(len(fake.requests), 1)


class PublicTests(unittest.TestCase):
    def setUp(self):
        selling(self)

    def test_the_public_issue_names_no_polar_id_and_quotes_no_answer(self):
        # The repository is public, and so are its issues and Actions logs.
        ids = {MAPPING["cutline"], *FILES, *BENEFIT["properties"]["files"]}
        said = b'{"error": "ResourceNotFound", "detail": "' + MAPPING["cutline"].encode() + b' is gone"}'
        files = {file_id: dict(record, is_uploaded=False) for file_id, record in list(FILES.items())[1:]}

        def answer(method, url, headers, body, timeout=None):
            if url == SITE_URL:
                raise OSError(f"reset while reading {MAPPING['cutline']}")
            if "/benefits/" in url and MAPPING["cutline"] in url:
                return 200, {}, json.dumps(BENEFIT).encode()
            if "/files/" in url:
                return FakeStore(files=files)(method, url, headers, body)
            return 404, {}, said

        env = {
            "POLAR_ACCESS_TOKEN": "polar_oat_secret",
            "POLAR_SERVER": "production",
            "POLAR_BENEFITS": json.dumps(dict(MAPPING, subprint="0f9d4f1e-0b5a-4f58-9a43-0c41ad7f0e2b")),
        }
        problems, notes = store_watch.watch(env, patient(answer), TODAY)
        text = store_watch.report(problems) + "".join(notes)
        self.assertIn("lists 1 file Polar has no record of", text)
        self.assertIn("never finished uploading", text)
        for secret in (*ids, env["POLAR_ACCESS_TOKEN"], "ResourceNotFound", "is gone", "reset while"):
            self.assertNotIn(
                secret,
                text,
                "the store-watch issue names products and statuses, never Polar's ids "
                "or its own words: say it through store_watch.plainly",
            )


class ExpiryTests(unittest.TestCase):
    def judge(self, **dates):
        return store_watch.expiry_problems(
            json.dumps({name: str(TODAY + datetime.timedelta(days)) for name, days in dates.items()}), TODAY
        )

    def test_a_token_is_named_from_fourteen_days_before_it_expires(self):
        self.assertEqual(self.judge(vercel=15), [])
        (problem,) = self.judge(vercel=14)
        self.assertIn("“vercel” expires on 2026-12-19, in 14 days", problem)
        self.assertIn("in 1 day.", self.judge(vercel=1)[0])
        self.assertIn("expires today", self.judge(vercel=0)[0])
        self.assertIn("expired on 2026-12-04", self.judge(vercel=-1)[0])

    def test_the_soonest_expiry_comes_first(self):
        release_token, vercel = self.judge(vercel=10, release=3, spare=200)
        self.assertIn("“release”", release_token)
        self.assertIn("“vercel”", vercel)

    def test_a_record_that_isnt_names_and_dates(self):
        for record in ('["2027-01-01"]', '{"vercel": "January"}', "not json"):
            with self.subTest(record):
                (problem,) = store_watch.expiry_problems(record, TODAY)
                self.assertTrue(problem.startswith("POLAR_TOKEN_EXPIRY isn't a JSON object"), problem)


class Clock:
    def __init__(self):
        self.now, self.slept = 0.0, []

    def __call__(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds
        self.slept.append(seconds)


def patient(urlopen, clock=None, **kwargs):
    clock = clock or Clock()
    return store_watch.Patience(urlopen, clock=clock, sleep=clock.sleep, **kwargs)


class PatienceTests(unittest.TestCase):
    def setUp(self):
        selling(self)

    def patience(self, *answers, clock=None):
        sent = []

        def urlopen(method, url, headers, body, timeout):
            sent.append(timeout)
            answer = answers[len(sent) - 1]
            if isinstance(answer, Exception):
                raise answer
            return answer

        clock = clock or Clock()
        return patient(urlopen, clock), sent, clock

    def test_a_blip_is_tried_again(self):
        attempt, sent, clock = self.patience(OSError("reset"), (502, {}, b""), (200, {}, b"ok"))
        self.assertEqual(attempt("GET", "u", {}, None), (200, {}, b"ok"))
        self.assertEqual((sent, clock.slept), ([30, 30, 30], [20, 20]))

    def test_polar_asking_for_fewer_requests_is_tried_again(self):
        attempt, sent, clock = self.patience((429, {}, b"slow down"), (200, {}, b"ok"))
        self.assertEqual(attempt("GET", "u", {}, None), (200, {}, b"ok"))
        self.assertEqual((sent, clock.slept), ([30, 30], [20]))

    def test_patience_rejects_non_positive_tries(self):
        with self.assertRaisesRegex(ValueError, "tries must be at least 1"):
            store_watch.Patience(tries=0)

    def test_name_of_passes_integer_edition_year_to_bundle_title(self):
        seen: list[object] = []

        def record_title(edition):
            seen.append(edition)
            return f"All Plugins {edition}"

        with mock.patch.object(store_watch.bundle, "title", side_effect=record_title):
            self.assertEqual(store_watch.name_of("edition-2027"), "All Plugins 2027")
        self.assertEqual(seen, [2027])
        self.assertIs(type(seen[0]), int)

    def test_a_refusal_is_not_tried_again(self):
        attempt, sent, clock = self.patience((401, {}, b"no"))
        self.assertEqual(attempt("GET", "u", {}, None)[0], 401)
        self.assertEqual((len(sent), clock.slept), (1, []))

    def test_an_outage_gives_up_after_three_tries(self):
        attempt, _, _ = self.patience((503, {}, b""), (503, {}, b""), (503, {}, b"down"))
        self.assertEqual(attempt("GET", "u", {}, None), (503, {}, b"down"))
        attempt, _, _ = self.patience(OSError("a"), OSError("b"), OSError("c"))
        with self.assertRaisesRegex(OSError, "c"):
            attempt("GET", "u", {}, None)

    def test_requests_fit_in_the_budget(self):
        clock = Clock()
        attempt, sent, _ = self.patience((502, {}, b""), (200, {}, b""), clock=clock)
        clock.now = store_watch.BUDGET_SECONDS - 5
        self.assertEqual(attempt("GET", "u", {}, None)[0], 502, "no room for another try")
        self.assertEqual((sent, clock.slept), ([5], []))
        clock.now = store_watch.BUDGET_SECONDS
        with self.assertRaises(store_watch.OutOfTime):
            attempt("GET", "u", {}, None)
        self.assertEqual(len(sent), 1)

    def test_a_store_that_hangs_every_request_still_leaves_time_for_the_issue(self):
        clock = Clock()

        def hang(method, url, headers, body, timeout):
            clock.now += timeout
            raise TimeoutError("timed out")

        mapping = dict.fromkeys(store_watch.expected_keys(), BENEFIT["id"])
        env = {"POLAR_ACCESS_TOKEN": "t", "POLAR_SERVER": "production", "POLAR_BENEFITS": json.dumps(mapping)}
        problems, _ = store_watch.watch(env, patient(hang, clock), TODAY)
        self.assertLessEqual(clock.now, store_watch.BUDGET_SECONDS)
        self.assertIn("didn't check its benefit or any after it", problems[-1])

    def test_watch_does_not_nest_site_retries(self):
        for kind, fail in (("OSError", OSError("reset")), ("502", (502, {}, b"bad gateway"))):
            with self.subTest(kind=kind):
                clock = Clock()
                site_calls = []

                def answer(method, url, headers, body, timeout, site_calls=site_calls, fail=fail):
                    if url == SITE_URL:
                        site_calls.append(timeout)
                        if isinstance(fail, Exception):
                            raise fail
                        return fail
                    return 404, {}, b""

                p = patient(answer, clock)
                store_watch.watch({"POLAR_SERVER": "production"}, p, TODAY)
                self.assertEqual(len(site_calls), p.tries)
                self.assertEqual(len(clock.slept), p.tries - 1)

    def test_the_job_has_time_to_file_the_issue_after_the_checks(self):
        text = (release.ROOT / ".github/workflows/store-watch.yml").read_text()
        minutes = int(text.split("timeout-minutes: ", 1)[1].split("\n", 1)[0])
        self.assertGreaterEqual(
            minutes * 60 - store_watch.BUDGET_SECONDS,
            120,
            "store-watch.yml's timeout-minutes leaves two minutes after BUDGET_SECONDS",
        )


class IssueTests(unittest.TestCase):
    def run_issue(self, body, open_issues):
        calls = []

        def run(*args):
            calls.append(args)
            return json.dumps(open_issues) if args[:2] == ("issue", "list") else ""

        store_watch.file_issue(body, "https://github.test/runs/1", run)
        return calls[1:]

    def test_a_first_problem_opens_the_issue(self):
        body = store_watch.report(["Cutline: broken."])
        other = {"number": 3, "title": "Something else", "body": body}
        self.assertEqual(
            self.run_issue(body, [other]), [("issue", "create", "--title", store_watch.ISSUE_TITLE, "--body", body)]
        )

    def test_the_same_problems_notify_once(self):
        body = store_watch.report(["Cutline: broken."])
        issue = {"number": 7, "title": store_watch.ISSUE_TITLE, "body": body.strip()}
        self.assertEqual(self.run_issue(body, [issue]), [])

    def test_changed_problems_update_the_issue_and_say_so(self):
        issue = {"number": 7, "title": store_watch.ISSUE_TITLE, "body": store_watch.report(["Cutline: broken."])}
        body = store_watch.report(["Cutline: broken.", "Lineage: broken."])
        # The comment first: it notifies, and once the body is up to date no later run would send it.
        self.assertEqual(
            self.run_issue(body, [issue]),
            [
                ("issue", "comment", "7", "--body", "What needs attention changed: https://github.test/runs/1"),
                ("issue", "edit", "7", "--body", body),
            ],
        )

    def test_a_clean_run_closes_the_issue(self):
        issue = {"number": 7, "title": store_watch.ISSUE_TITLE, "body": "old"}
        self.assertEqual(
            self.run_issue(None, [issue]),
            [("issue", "close", "7", "--comment", "Every store check passes again: https://github.test/runs/1")],
        )
        self.assertEqual(self.run_issue(None, []), [])

    def test_the_issue_says_how_to_close_it(self):
        self.assertIn("gh workflow run store-watch.yml", store_watch.report(["x"]))


class WatchTests(unittest.TestCase):
    def setUp(self):
        selling(self)
        keys = store_watch.expected_keys()
        self.mapping = dict.fromkeys(keys, BENEFIT["id"])
        self.env = {
            "POLAR_ACCESS_TOKEN": "polar_oat_test",
            "POLAR_SERVER": "production",
            "POLAR_BENEFITS": json.dumps(self.mapping),
            "POLAR_TOKEN_EXPIRY": '{"vercel": "2027-06-01"}',
        }
        self.site = healthy(keys, self.mapping)

    def test_a_healthy_store_passes(self):
        fake = FakeStore(self.site, benefits={BENEFIT["id"]: BENEFIT})
        self.assertEqual(store_watch.watch(self.env, patient(fake), TODAY), ([], []))
        self.assertEqual(fake.requests[0][:2], ("GET", SITE_URL))

    def test_a_site_that_cant_be_read_is_a_problem(self):
        fake = FakeStore(None, benefits={BENEFIT["id"]: BENEFIT})
        problems, _ = store_watch.watch(self.env, patient(fake), TODAY)
        self.assertEqual(problems, [f"The site's store status at {SITE_URL} can't be read (answered 404)."])

    def test_an_answer_the_watch_doesnt_understand_is_a_problem_not_a_crash(self):
        site = copy.deepcopy(self.site)
        del site["items"]["cutline"]["product"]["prices"]
        (problem,) = store_watch.watch(self.env, patient(FakeStore(site, benefits={BENEFIT["id"]: BENEFIT})), TODAY)[0]
        self.assertEqual(problem, f"The site's store status at {SITE_URL} can't be read (KeyError).")

    def test_a_passing_polar_failure_on_the_site_is_tried_again(self):
        fake = FakeStore(dict(self.site, polar=0), benefits={BENEFIT["id"]: BENEFIT})
        answers = [dict(self.site, polar=0), self.site]

        def site_then_polar(method, url, headers, body, timeout=None):
            if url == SITE_URL:
                return 200, {}, json.dumps(answers.pop(0)).encode()
            return fake(method, url, headers, body)

        self.assertEqual(store_watch.watch(self.env, patient(site_then_polar), TODAY), ([], []))
        self.assertEqual(answers, [])

    def test_a_refused_site_token_is_not_tried_again(self):
        fake = FakeStore(dict(self.site, polar=401), benefits={BENEFIT["id"]: BENEFIT})
        problems, _ = store_watch.watch(self.env, patient(fake), TODAY)
        self.assertIn("Polar refused the site's token (401)", problems[0])
        self.assertEqual(sum(url == SITE_URL for _, url, _ in fake.requests), 1)

    def test_a_site_polar_turns_away_is_unread_not_at_fault_and_is_asked_once(self):
        # web/server/store-status.ts and polar.ts keep the site's 429 for a minute: asked again sooner, it says the same.
        fake = FakeStore(dict(self.site, polar=429), benefits={BENEFIT["id"]: BENEFIT})
        clock = Clock()
        (problem,) = store_watch.watch(self.env, patient(fake, clock), TODAY)[0]
        self.assertIn("the watch couldn't check what the site sells", problem)
        self.assertIn("not a fault in the store", problem)
        self.assertEqual((sum(url == SITE_URL for _, url, _ in fake.requests), clock.slept), (1, []))

    def test_polar_going_quiet_on_one_benefit_is_a_problem_not_a_crash(self):
        def silent(method, url, headers, body, timeout=None):
            if url == SITE_URL:
                return 200, {}, json.dumps(self.site).encode()
            raise OSError("connection reset")

        problems, _ = store_watch.watch(dict(self.env, POLAR_BENEFITS='{"cutline": "b1"}'), patient(silent), TODAY)
        self.assertIn(
            "Cutline: Polar didn't answer for the benefit POLAR_BENEFITS names for `cutline` (OSError).", problems
        )

    def test_missing_release_settings_are_problems(self):
        env = dict(self.env, POLAR_ACCESS_TOKEN="", POLAR_BENEFITS="[]")
        problems, _ = store_watch.watch(env, patient(FakeStore(self.site)), TODAY)
        self.assertIn("POLAR_BENEFITS in the release environment can't be read: not a JSON object", problems)
        self.assertTrue(problems[-1].startswith("The release environment has no POLAR_ACCESS_TOKEN."))

    def test_a_retired_products_benefit_is_a_note_and_left_alone(self):
        env = dict(self.env, POLAR_BENEFITS=json.dumps(dict(self.mapping, gone="b-gone")))
        fake = FakeStore(self.site, benefits={BENEFIT["id"]: BENEFIT})
        with mock.patch.object(store_watch.release.catalog, "archive", return_value={"gone": {}}):
            problems, (note,) = store_watch.watch(env, patient(fake), TODAY)
        self.assertEqual(problems, [])
        self.assertIn("POLAR_BENEFITS still names `gone`, which is retired", note)
        self.assertNotIn("b-gone", json.dumps(fake.requests))

    def test_unrecorded_expiry_is_a_note_not_a_failure(self):
        env = dict(self.env, POLAR_TOKEN_EXPIRY="")
        problems, (note,) = store_watch.watch(
            env, patient(FakeStore(self.site, benefits={BENEFIT["id"]: BENEFIT})), TODAY
        )
        self.assertEqual(problems, [])
        self.assertIn("POLAR_TOKEN_EXPIRY", note)


class HiddenStoreTests(unittest.TestCase):
    def setUp(self):
        patch = mock.patch.object(release.catalog, "paid_listed", return_value=False)
        patch.start()
        self.addCleanup(patch.stop)

    def test_a_site_that_lists_no_paid_product_is_expected_to_sell_nothing(self):
        self.assertEqual(store_watch.expected_keys(), [])
        self.assertEqual(
            store_watch.site_problems(
                {"server": "production", "token": True, "polar": None, "items": {}}, MAPPING, "production"
            ),
            [],
        )

    def test_the_watch_says_it_expects_nothing_and_still_checks_every_benefit(self):
        env = {
            "POLAR_ACCESS_TOKEN": "polar_oat_test",
            "POLAR_SERVER": "production",
            "POLAR_BENEFITS": json.dumps(dict.fromkeys(store_watch.benefit_keys(), BENEFIT["id"])),
            "POLAR_TOKEN_EXPIRY": '{"vercel": "2027-06-01"}',
        }
        site = {"server": "production", "token": True, "polar": None, "items": {}}
        fake = FakeStore(site, benefits={BENEFIT["id"]: BENEFIT})
        problems, (note,) = store_watch.watch(env, patient(fake), TODAY)
        self.assertEqual(problems, [])
        self.assertIn("The site lists no paid plug-in (web/lib/listing.ts)", note)
        self.assertIn(
            ("GET", f"{store.APIS['production']}/benefits/{BENEFIT['id']}"), [request[:2] for request in fake.requests]
        )

    def test_a_sold_product_with_no_benefit_is_reported_while_the_site_lists_none(self):
        # Releases reach the store whatever the site lists, and store.require stops one with no benefit part way.
        mapping = dict.fromkeys(store_watch.benefit_keys(), BENEFIT["id"])
        del mapping["cutline"]
        polar = store.Polar("t", "production", FakeStore({}, benefits={BENEFIT["id"]: BENEFIT}))
        (problem,) = store_watch.benefit_problems(polar, mapping)
        self.assertIn("Cutline: POLAR_BENEFITS in the release environment has no benefit for `cutline`", problem)
        former = {"cutline": [{"slug": "old-cutline", "name": "Old"}]}
        with mock.patch.object(release.catalog, "former", return_value=former):
            problems = store_watch.benefit_problems(polar, {**mapping, "old-cutline": BENEFIT["id"]})
        self.assertIn("former slug `old-cutline`: rename that key", problems[0])


class WorkflowTests(unittest.TestCase):
    def test_the_watch_runs_daily_with_the_release_token_and_can_file_its_issue(self):
        text = (release.ROOT / ".github/workflows/store-watch.yml").read_text()
        for line in (
            "  schedule:\n    - cron: ",
            "  workflow_dispatch:",
            "    environment: release",
            "      issues: write",
            "python3 factory/release/store_watch.py --issue",
            "POLAR_ACCESS_TOKEN: ${{ secrets.POLAR_ACCESS_TOKEN }}",
            "POLAR_TOKEN_EXPIRY: ${{ vars.POLAR_TOKEN_EXPIRY }}",
        ):
            self.assertIn(
                line, text, "store-watch.yml runs the watch once a day in the release environment and keeps its issue"
            )
        cron = text.split("- cron: ", 1)[1].split("\n", 1)[0].strip("\"'")
        minute, hour, *every = cron.split()
        self.assertEqual(every, ["*", "*", "*"], "the watch runs every day")
        self.assertTrue(minute.isdigit() and hour.isdigit(), "the watch runs once a day")


if __name__ == "__main__":
    unittest.main()
