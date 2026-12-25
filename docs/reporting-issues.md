# How to write an issue

A good report lets someone else see the same bug without asking you ten questions. Issues may be written in **English or Russian**. One problem per issue; if you found three bugs, open three issues (a short list in one issue is fine for tiny things).

Before you write: look at the [known issues](../README.md#known-issues), the [changelog](../CHANGELOG.md) and the open issues. If your problem is already there, add what you know as a comment instead of opening a new issue. Check also that you are on the [latest release](https://github.com/stxlvn/cod4_enhanced/releases/latest); a bug may be fixed already.

## Bug report: what to include

1. **Mod version.** The release name (for example `0.1.6-beta`). A nightly build: say so and give the date.
2. **How you play.** Network (over Steam or by IP: host or partner) or split screen on one PC. For a network game tell who had the problem: the host, the partner, or both.
3. **Where.** The mission name (as the game shows it, any language is fine) and the moment: "right after the first white screen", "when the helicopter goes down", "at the tank in the alley". If you can, say how long into the mission and whether you had restarted from a checkpoint.
4. **What happened, what you expected.** Two short sentences are enough. "I walk forward on my own and cannot go back" is a good sentence. "It's broken" is not.
5. **Steps.** What you did, in order, from loading the mission. If it does not happen every time, say how often (for example "3 times out of 5").
6. **The report file.** In the game, right after the problem: pause menu → **Report a Bug** (or `coop_report` in the console). The zip in `cod4coop\reports` in the game folder holds the log, a screenshot and the last crash dump, and in a network game the partner's log too. Drag it into the issue.
7. **A video or screenshot** if the bug is something you see (a missing texture, a body in the wrong place, a stuck camera). Seconds before and after the problem help most.
8. **Your setup**, if it could matter: Windows version (or the Linux system and the Proton version), graphics card, windowed or full screen, a pad or keyboard and mouse, the game's language.

A crash or a freeze: also say what was on screen and whether the game window closed or froze. Copy `cod4coop\coop.log` from the game folder of **every PC that played** (it goes on across the game's starts; past 8 MB the older part is `coop.log.old`). It holds the place of the fault. The dump of a crash is in `iw3sp_data\minidumps`; a report made after the next start (`coop_report` in the console) takes the newest one along.

## What to remove before you post

Issues are public. Look through the files first:

- The report file has your Windows user name and folders taken out. A log you copied by hand still has them: replace the name with `<user>`.
- Do not post IP addresses, Steam IDs, tokens or passwords. Replace them with `<hidden>`. The logs hold the addresses you connected by.
- Do not attach game files (scripts, maps, sounds, textures) or other people's saves.

## Title

Short and specific: the mission or feature first, the symptom after. Good: `War Pig: player 2 is stuck behind the tank`. Poor: `Bug`, `Help`, `Doesn't work`.

## Suggestions

Say what you want, and why (what annoys you now). One idea per issue. If you know how another game or mod does it, add a link.

## After you post

- You may be asked for another log or a test build; please answer in the same issue.
- If the problem is fixed, the issue is closed with the commit or release. If you can still see it in a newer build, write so in a comment and add a new report file.
- Do not add "+1" comments to old issues; use the reaction button. Add a comment when you have new facts: another mission, another build, a report file.

## A short template

```
Version: 0.1.6-beta
Play mode: network over Steam, I am the partner / host
Mission and moment: Blackout, after the second checkpoint
What happened: I stood still and could not shoot
What I expected: to walk on with the squad
Steps / how often: 2 times out of 3, after a restart from the checkpoint
Attached: the zip from cod4coop\reports (IP addresses removed)
```
