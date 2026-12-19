"""Update acceptance rules: header validation, ordering, downgrade, size, protected fallback."""
import pytest

from device import HEADER_SIZE, MAX_PAYLOAD, make_image


@pytest.mark.req("REQ-001")
@pytest.mark.parametrize("byte", range(HEADER_SIZE))
def test_header_with_any_single_bit_flipped_is_rejected(provisioned, byte):
    header = bytearray(make_image(2, 500)[:HEADER_SIZE])
    header[byte] ^= 0x01
    assert provisioned.cmd("BEGIN " + header.hex()) == "ERR BAD_HEADER"


@pytest.mark.req("REQ-001")
@pytest.mark.parametrize("text", ["BEGIN 00", "BEGIN zz", "BEGIN " + "00" * HEADER_SIZE])
def test_malformed_or_blank_headers_are_rejected(provisioned, text):
    assert provisioned.cmd(text).startswith("ERR")


@pytest.mark.req("REQ-001")
def test_version_zero_is_not_a_valid_image(provisioned):
    assert provisioned.install(make_image(0, 500)) == "ERR BAD_HEADER"


@pytest.mark.req("REQ-002")
@pytest.mark.parametrize("offset", [0, 1, 255, 256, 999, 1999])
def test_corrupted_download_is_never_committed(provisioned, offset):
    image = bytearray(make_image(2, 2000))
    image[HEADER_SIZE + offset] ^= 0x80  # header CRC still matches the original payload
    assert provisioned.install(bytes(image)) == "ERR CRC_MISMATCH"
    assert provisioned.status()["B"]["state"] == "EMPTY"
    provisioned.power_cycle()
    assert provisioned.boot()["version"] == 1


@pytest.mark.req("REQ-003")
def test_update_leaves_the_running_image_untouched(provisioned):
    assert provisioned.install(make_image(2, 6000, seed=9)) == "OK"
    status = provisioned.status()
    assert status["A"] == {"state": "CONFIRMED", "version": 1, "attempts": 0}
    assert status["B"]["state"] == "PENDING" and status["B"]["version"] == 2


@pytest.mark.req("REQ-003")
def test_failed_update_keeps_running_image_bootable(provisioned):
    image = bytearray(make_image(2, 1000))
    image[HEADER_SIZE + 5] ^= 0xFF
    provisioned.install(bytes(image))
    provisioned.power_cycle()
    booted = provisioned.boot()
    assert booted["ok"] and booted["slot"] == "A" and booted["version"] == 1


@pytest.mark.req("REQ-004")
def test_chunks_need_an_open_session(provisioned):
    assert provisioned.cmd("CHUNK 0 " + "00" * 16) == "ERR NO_SESSION"
    assert provisioned.cmd("END") == "ERR NO_SESSION"


@pytest.mark.req("REQ-004")
def test_chunks_must_arrive_in_order(provisioned):
    image = make_image(2, 600)
    provisioned.ok("BEGIN " + image[:HEADER_SIZE].hex())
    payload = image[HEADER_SIZE:]
    assert provisioned.cmd("CHUNK 256 " + payload[256:512].hex()) == "ERR OUT_OF_ORDER"
    provisioned.ok("CHUNK 0 " + payload[:256].hex())
    assert provisioned.cmd("CHUNK 0 " + payload[:256].hex()) == "ERR OUT_OF_ORDER"  # replay


@pytest.mark.req("REQ-004")
def test_data_beyond_declared_length_is_refused(provisioned):
    image = make_image(2, 300)
    provisioned.ok("BEGIN " + image[:HEADER_SIZE].hex())
    assert provisioned.cmd("CHUNK 0 " + (image[HEADER_SIZE:] + b"\x00").hex()) == "ERR OUT_OF_ORDER"


@pytest.mark.req("REQ-004")
def test_update_cannot_finish_with_missing_data(provisioned):
    image = make_image(2, 600)
    provisioned.ok("BEGIN " + image[:HEADER_SIZE].hex())
    provisioned.ok("CHUNK 0 " + image[HEADER_SIZE : HEADER_SIZE + 256].hex())
    assert provisioned.cmd("END") == "ERR INCOMPLETE"
    assert provisioned.status()["B"]["state"] == "EMPTY"


@pytest.mark.req("REQ-005")
@pytest.mark.parametrize("version", [1])
def test_same_version_as_installed_is_rejected(provisioned, version):
    assert provisioned.install(make_image(version, 400)) == "ERR DOWNGRADE"


@pytest.mark.req("REQ-005")
def test_older_version_is_rejected_after_upgrade(provisioned):
    assert provisioned.install(make_image(5, 400)) == "OK"
    provisioned.power_cycle()
    assert provisioned.boot()["version"] == 5
    provisioned.ok("CONFIRM")
    for version in (4, 3, 1, 5):
        assert provisioned.install(make_image(version, 400)) == "ERR DOWNGRADE"
    assert provisioned.install(make_image(6, 400)) == "OK"


@pytest.mark.req("REQ-009")
def test_oversize_image_is_rejected_before_any_erase(provisioned):
    ops_before = provisioned.cmd("OPS")
    big = make_image(2, MAX_PAYLOAD + 1)
    assert provisioned.cmd("BEGIN " + big[:HEADER_SIZE].hex()) == "ERR TOO_LARGE"
    assert provisioned.cmd("OPS") == ops_before


@pytest.mark.req("REQ-009")
def test_largest_possible_image_is_accepted(provisioned):
    assert provisioned.install(make_image(2, MAX_PAYLOAD), chunk=2048) == "OK"
    provisioned.power_cycle()
    assert provisioned.boot()["version"] == 2


@pytest.mark.req("REQ-010")
def test_no_update_while_an_image_is_unconfirmed(provisioned):
    assert provisioned.install(make_image(2, 400)) == "OK"
    assert provisioned.install(make_image(3, 400)) == "ERR PENDING_IMAGE"
    provisioned.power_cycle()
    assert provisioned.boot()["tentative"]
    assert provisioned.install(make_image(3, 400)) == "ERR PENDING_IMAGE"
    provisioned.ok("CONFIRM")
    assert provisioned.install(make_image(3, 400)) == "OK"
