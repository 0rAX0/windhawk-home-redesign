# Home page: enabled mods first, one search, and filters

**Related:** #953 (Fluent 2 restyle). This is about layout and navigation, and works with either look.

## The problem

With around 30 mods installed, the home page is hard to use:

- Enabled and disabled mods are mixed together.
- There's no way to narrow the list by what a mod changes (taskbar, File Explorer, ...).
- Search on the home page only covers installed mods. Finding a new one means switching to Explore and searching again.

## Proposal

1. **Enabled** mods first, then **Disabled** as a compact, collapsible list, then **Featured**, which can be turned off.
2. **One search box** for installed and online mods, with results grouped as installed and available.
3. **Filter pills** under the search box: File Explorer, Taskbar, Start menu, Notifications and so on.
4. **Update badges** on the cards.
5. **The first readme screenshot** on each card, optional. GIFs stay still until hovered.
6. A mod that's just been toggled **stays in place** until the page is reopened, so it doesn't jump away from the pointer.

Custom groups and multi-select should stay as they are today.

## Prototype

I built this as a mod for 2.0 beta 1, using `WhUiExtensionRegister`. It draws its own home page over the current one and uses the app's existing commands to list and toggle mods. It's a demonstration, not code I'd suggest merging, and it doesn't include groups or multi-select.

_(screenshots here)_

## One thing that needs your input: categories

Mods don't declare a category, so the prototype guesses one from the name, description and target processes. It's often good enough, but it gets some wrong, and it only works with English text.

An optional metadata line would fix that, for example:

```
// @category taskbar
```

It would take a fixed list of values, allow more than one, and mods without it would appear under "Other".

## Questions

- Would you want any of this in Windhawk?
- If so, which parts, and would you rather have small separate PRs?
- Is `@category` something you'd consider?
