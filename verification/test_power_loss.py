"""Power-loss injection: cut power at every flash operation and check the device still works."""
import pytest

from device import make_image

# A 3 KB update uses about 15 flash operations; cutting beyond the end means the update completes.
UPDATE_CUTS = list(range(1, 25))
BOOT_CONFIRM_CUTS = list(range(1, 7))


def assert_recovers(sim, next_version):
    """After a reset the device must boot a valid image and still accept a further update."""
    sim.power_cycle()
    booted = sim.boot()
    assert booted["ok"], booted
    if booted["tentative"]:
        sim.ok("CONFIRM")
    assert sim.install(make_image(next_version, 700, seed=3)) == "OK"
    sim.power_cycle()
    after = sim.boot()
    assert after["ok"] and after["version"] == next_version
    return booted["version"]


@pytest.mark.req("REQ-006")
@pytest.mark.parametrize("cut", UPDATE_CUTS)
def test_power_cut_during_update(provisioned, cut):
    provisioned.ok(f"POWERCUT {cut}")
    provisioned.install(make_image(2, 3000, seed=5))
    version = assert_recovers(provisioned, 3)
    assert version in (1, 2)


@pytest.mark.req("REQ-006")
def test_update_that_finishes_before_the_cut_is_kept(provisioned):
    provisioned.ok("POWERCUT 200")
    assert provisioned.install(make_image(2, 3000, seed=5)) == "OK"
    assert assert_recovers(provisioned, 3) == 2


@pytest.mark.req("REQ-006")
@pytest.mark.parametrize("cut", BOOT_CONFIRM_CUTS)
def test_power_cut_during_boot_and_confirm(provisioned, cut):
    assert provisioned.install(make_image(2, 1200)) == "OK"
    provisioned.power_cycle()
    provisioned.ok(f"POWERCUT {cut}")
    provisioned.boot()
    provisioned.cmd("CONFIRM")
    assert assert_recovers(provisioned, 3) in (1, 2)


@pytest.mark.req("REQ-006")
def test_repeated_power_cuts_never_brick_the_device(provisioned):
    for cut in (3, 1, 7, 2, 5, 4):
        provisioned.ok(f"POWERCUT {cut}")
        provisioned.install(make_image(2, 2000))
        provisioned.power_cycle()
        provisioned.boot()
    provisioned.power_cycle()
    assert provisioned.boot()["ok"]
