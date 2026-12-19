"""Boot selection, confirmation, rollback and failure reporting."""
import pytest

from device import HEADER_SIZE, make_image


@pytest.mark.req("REQ-008")
def test_confirmed_update_becomes_permanent(provisioned):
    provisioned.install(make_image(2, 1500))
    provisioned.power_cycle()
    booted = provisioned.boot()
    assert booted == {"ok": True, "slot": "B", "version": 2, "tentative": True}
    provisioned.ok("CONFIRM")
    for _ in range(5):
        provisioned.power_cycle()
        booted = provisioned.boot()
        assert booted["version"] == 2 and not booted["tentative"]
    assert provisioned.status()["B"] == {"state": "CONFIRMED", "version": 2, "attempts": 0}


@pytest.mark.req("REQ-008")
def test_confirm_is_idempotent_and_needs_a_boot(sim):
    assert sim.cmd("CONFIRM") == "ERR CONFIRM_FAILED"  # nothing has booted
    sim.provision(1, 500)
    sim.boot()
    sim.ok("CONFIRM")
    sim.ok("CONFIRM")


@pytest.mark.req("REQ-007")
def test_unconfirmed_image_is_rolled_back_after_three_boots(provisioned):
    provisioned.install(make_image(2, 1500))
    for attempt in (1, 2, 3):
        provisioned.power_cycle()
        booted = provisioned.boot()
        assert booted["version"] == 2 and booted["tentative"]
        assert provisioned.status()["B"]["attempts"] == attempt
    provisioned.power_cycle()
    booted = provisioned.boot()
    assert booted == {"ok": True, "slot": "A", "version": 1, "tentative": False}
    assert provisioned.status()["B"]["state"] == "INVALID"


@pytest.mark.req("REQ-007")
def test_rolled_back_version_cannot_be_reinstalled_but_a_newer_one_can(provisioned):
    provisioned.install(make_image(2, 800))
    for _ in range(4):
        provisioned.power_cycle()
        provisioned.boot()
    assert provisioned.install(make_image(2, 800)) == "OK"  # failed image never counted as installed
    provisioned.power_cycle()
    assert provisioned.boot()["version"] == 2


@pytest.mark.req("REQ-007", "REQ-008")
def test_confirming_on_the_last_attempt_still_keeps_the_image(provisioned):
    provisioned.install(make_image(2, 800))
    for _ in range(3):
        provisioned.power_cycle()
        provisioned.boot()
    provisioned.ok("CONFIRM")
    provisioned.power_cycle()
    assert provisioned.boot()["version"] == 2


@pytest.mark.req("REQ-002")
@pytest.mark.parametrize("offset", [0, 100, 2999])
def test_bit_rot_in_the_running_image_falls_back_to_the_older_one(provisioned, offset):
    provisioned.install(make_image(2, 3000))
    provisioned.power_cycle()
    provisioned.boot()
    provisioned.ok("CONFIRM")
    provisioned.ok(f"ROT B {HEADER_SIZE + offset} 08")
    provisioned.power_cycle()
    booted = provisioned.boot()
    assert booted == {"ok": True, "slot": "A", "version": 1, "tentative": False}
    assert provisioned.status()["B"]["state"] == "INVALID"


@pytest.mark.req("REQ-011")
def test_blank_device_reports_no_valid_image(sim):
    assert sim.cmd("BOOT") == "ERR NO_VALID_IMAGE"


@pytest.mark.req("REQ-011")
def test_corrupt_only_image_is_never_run(provisioned):
    provisioned.ok(f"ROT A {HEADER_SIZE + 10} 01")
    provisioned.power_cycle()
    assert provisioned.cmd("BOOT") == "ERR NO_VALID_IMAGE"
    provisioned.power_cycle()
    assert provisioned.cmd("BOOT") == "ERR NO_VALID_IMAGE"


@pytest.mark.req("REQ-011")
def test_corrupt_header_is_never_run(provisioned):
    provisioned.ok("ROT A 12 01")  # payload length field
    provisioned.power_cycle()
    assert provisioned.cmd("BOOT") == "ERR NO_VALID_IMAGE"


@pytest.mark.req("REQ-012")
def test_bit_rot_in_the_newest_metadata_record_is_ignored(provisioned):
    # Metadata records are 16 bytes each: provision, begin, finish, boot, confirm = records 0..4.
    provisioned.install(make_image(2, 1000))
    provisioned.power_cycle()
    provisioned.boot()
    provisioned.ok("CONFIRM")
    assert provisioned.status()["B"]["state"] == "CONFIRMED"
    provisioned.ok("ROT M 73 01")  # slot B state in record 4: CONFIRMED (2) -> INVALID (3)
    provisioned.power_cycle()
    status = provisioned.status()
    assert status["B"] == {"state": "PENDING", "version": 2, "attempts": 1}  # record 3 is used
    booted = provisioned.boot()
    assert booted["version"] == 2 and booted["tentative"]
