# Demo script

A 90 second walkthrough on one machine. It needs a built server, Python with
the development requirements and the pinned Godot build from
`client/.godot-version`. Every certificate and token is generated in a
temporary directory and nothing leaves 127.0.0.1.

0 to 15 s. Run the scenarios and point at one result line per case. Normal
play stays at observe. Each obvious cheat shows the rule that caught it and
how long it took. The script exits non-zero when a T1 cheat is not flagged
within 5 seconds. `docs/demo-output.txt` keeps a run where that happened.

```powershell
./scripts/run-scenarios.ps1
```

15 to 60 s. Start a match with three bots and a speed cheater, then play in
the Godot window. The scoreboard is on Tab and the restricted banner appears
when the server throttles the cheater.

```powershell
./scripts/play-demo.ps1 -GodotPath C:/local/godot.exe -Cheat speed -Seconds 60
```

60 to 90 s. Close the client. The script prints the detections it read from
the server log, each with player, rule and level. Finish on
`docs/evaluation.md` for the measured rates and the T2 miss.

A recorded headless run of the same command with `-Seconds 120 -Headless`
ended its round with player 9 at 10 kills. The client and server agreed on
all four scores. The server logged 1890 detections and the 20 the script
printed were all for the cheater, player 10.
