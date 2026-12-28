# Multiple accounts for Claude Code and Antigravity CLI (Omarchy)

Omarchy manages several accounts per agent with `omarchy agent account`.

## Add an account

The last word is a name you pick for the account.

```bash
omarchy agent account add claude Work     # Claude Code
omarchy agent account add agy Work        # Antigravity (Gemini)
```

1. A private browser window opens. Close any private window already open first, or the site may reuse that login.
2. Sign in with the **other** account, not the one already in use.
3. Omarchy switches to the new account automatically.

Don't run `claude auth logout` or `agy logout` before adding. Logging out revokes the saved sign-in.

## Switch and manage

```bash
omarchy agent account list                  # accounts and usage limits
omarchy agent account use claude Work       # switch to Work
omarchy agent account use claude next       # cycle through accounts
omarchy agent account use agy Main          # switch Antigravity back to Main
omarchy agent account rename claude Work Office
omarchy agent account remove claude Office
omarchy agent account threshold claude 90   # offer to switch at 90% usage
omarchy agent account add --reauth Work claude   # sign in again if a login expired
```

## After switching

Keep launching `claude` and `agy` as usual.

- **Claude:** running sessions normally move to the new account on their next message. If one can't move yet, the command says so.
- **Antigravity:** running sessions stay on their old account, so restart `agy`.

## Hand-made Claude profiles

Separate config folders such as `~/.claude-second` don't appear in Omarchy's account list. To switch to those accounts this way, add them with `omarchy agent account add claude <name>`. The old folders can stay, as they hold their own history.
