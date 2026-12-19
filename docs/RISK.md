# Risk analysis (ISO 14971-style, simplified)

Educational exercise for a firmware update mechanism. It is not a real device and makes no
regulatory compliance claim.

| ID | Hazard | Cause | Harm | Control (requirement) | Residual |
| --- | --- | --- | --- | --- | --- |
| H-01 | Device bricked: no bootable firmware | Update erases the only good image; power loss at the wrong moment | Loss of therapy or monitoring | REQ-003, REQ-006, REQ-010, REQ-011, REQ-012 | Low |
| H-02 | Corrupt firmware executes | Transmission error, flash bit rot, wrong file | Unpredictable behaviour | REQ-001, REQ-002 | Low |
| H-03 | Rollback to a vulnerable version | Attacker or operator installs an old image | Known flaws reintroduced | REQ-005 | Medium: images are not signed (see roadmap) |
| H-04 | Interrupted update leaves a partial image | Power loss, link drop, truncated or oversize download | Half-written firmware boots | REQ-003, REQ-004, REQ-006, REQ-009 | Low |
| H-05 | Boot loop on a bad update | New image crashes on start | Device unavailable until serviced | REQ-007, REQ-008, REQ-010, REQ-012 | Low |
