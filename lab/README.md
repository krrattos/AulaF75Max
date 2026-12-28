# AULA F75 Max Linux timing lab

This standalone benchmark uses only the wired 0c45:800a interface 3,
FF13:0001, revision 0108, with the existing product and descriptor checks.
It sends temporary rainbow frames with 80 keys and two black reserved
records in six pages. It never sends a wireless profile or persistent save.
It does not install a plugin. The last volatile frame may remain visible.

## Run on CachyOS

Build with GCC and hidapi-hidraw >= 0.14. Quit OpenRGB including the tray
and server, and any other keyboard control software. Use the normal desktop
account with the existing targeted udev rule. Keep the same USB connection
for comparable results. Ctrl+C stops at a frame boundary.

```sh
make test
make
bash run-benchmark.sh --seconds 5 --timing 5 2 2 5
bash run-benchmark.sh --seconds 5 --timing 5 2 4 5 --gap 2
bash run-benchmark.sh --seconds 5 --adaptive
```

Use --gap 0–6 to add a fixed inter-frame delay in milliseconds.
The arguments are the header ACK wait, each page delay, extra data-tail
delay before apply, and apply ACK wait, in milliseconds. The ranges are
1–5, 1–2, 1–6 and 1–5. A fixed run still uses v0.1.7's rejection response.
An explicit FF adds up to 1 ms before the affected command on future
frames, decaying after 80 first-reply successes. The header adjustment
is an inter-frame gap. The apply adjustment adds to the requested tail.

With --adaptive, each ACK wait also decreases by 1 ms after 120 consecutive
first-reply successes, down to 1 ms. A success after polling raises that wait by
1 ms up to 5 ms. A rejection resets the streak and adjusts the pre-command
gap. These are experiments. The initial adaptive run failed on hardware.

Without --timing or --adaptive the tool starts at 5/2/2/5 and tries
one lower setting at a time, for 5 seconds each by default. It confirms
the chosen profile for 10 seconds. Use --seconds 1–180 and --confirm 10–180
to change those durations. A failed transfer, unexpected reply or exhausted
command stops the sweep. A profile over the recovery budget must be followed
by revalidation of the prior profile before trying another field.

## Reading the output

The initial frame is checked separately. The timed rate counts only frames
with both validated ACKs and all six page writes. A header may succeed
even if a later page or apply fails. Phase times include the command write,
wait, reads, polling and retry overhead. They exclude page and tail delays.
The per-wait breakdown groups by the initial ACK delay, including retries.

- first means a matching success on the first read.
- polled means success after extra reads without a resend.
- recovered means success after one explicit FF and one resend.
- pending counts matching non-success, non-FF replies. Unexpected counts
  short or mismatched replies. Neither is an ACK. Each send gets up to
  four reads. Only a matching FF authorizes a resend.
- failed counts commands without a validated success. exhausted counts
  protocol failures within that total. HID errors are reported separately.

A pass requires the full duration, zero failures or unexpected replies,
at most one recovered command per 200 frames and one poll-only success per
100 frames. These are experimental selection limits. Check the moving rainbow
for visible flicker, frozen colors or missing keys. Acknowledged throughput
measures the host protocol, not physical LED refresh. The benchmark does
not exercise OpenRGB Effects or the receiver. Packet, pacing and mocked
HID tests run with make test. Source licensed GPL-2.0-or-later.
