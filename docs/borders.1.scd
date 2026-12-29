borders(1)

# NAME

JankyBorders - A window border system for macOS

# SYNOPSIS

*borders [options]*

# DESCRIPTION

*JankyBorders* is a lightweight tool designed to add colored borders to
user windows on macOS 14.0+. It enhances the user experience by visually
highlighting the currently focused window without relying on the accessibility
API, thereby being faster than comparable tools.

# OPTIONS

*style=<style>*
	Specifies the border style: _round_, _uniform_, _square_, or _none_.
	_none_ disables border drawing without discarding the other settings.
	For adaptive round borders, windows reporting a corner radius of _0_ or _1_
	remain completely square across both double-border layers.

*animation=<modes>*
	Specifies one or more animation modes for the focused window
	border, separated by commas. Available modes: _none_ (no
	animation), _fade_ (opacity fades in), _ramp_ (glow grows
	from zero to full), _slide_ (border slides from old window
	position), _pulse_ (adaptive breathing effect that expands thin borders
	more than thick borders). Multiple modes can be combined, e.g.
	animation=fade,ramp or animation=slide,pulse. Selected modes
	run simultaneously. The old border
	immediately switches to its inactive color and only the newly focused
	border animates. Focus changes while the primary mouse button is held
	are applied without animation. Ramp requires a glow color. Use
	animation=none by itself to disable animations.

*animation_duration=<seconds>*
	Sets the duration shared by all selected focus animations in seconds.
	The value must be from _0.01_ through _60_. The default is _0.25_.

*animation_easing=<easing>*
	Sets the slide easing curve. Available values: _linear_,
	_ease_in_expo_, _ease_out_expo_, and _ease_in_out_expo_. The
	default is _linear_. Other animation modes are not affected.

*active_color=<color>*
	Sets the border color for the focused window (format: _0xAARRGGBB_). For
	instance, active_color=0xff00ff00 creates a green border. Use
	_double(<color>,<color>)_ to draw independently styled outer and inner
	borders. Each nested color accepts the complete color syntax described
	below.

*inactive_color=<color>*
	Sets the border color for all windows not in focus.

*background_color=<color>*
	Sets the background fill color for all windows (only _0xAARRGGBB_ arguments supported).
	With the default _background_host=auto_, the fill is kept below the application
	window regardless of the border order. Explicit host selection can change this.
	Acts as the fallback when a focused-state override is not configured.

*active_background_color=<color>*
	Overrides the background fill color for the focused window.

*inactive_background_color=<color>*
	Overrides the background fill color for unfocused windows.

*background_host=<host>*
	Selects the window that owns background fill and blur. _auto_ (the default)
	uses the border window with _order=below_ and a target-sized companion window
	with _order=above_. _border_ forces the original single-window implementation
	with either order; with _order=above_, fill and blur are composited above the
	application. _companion_ forces the target-sized companion with either order
	and keeps blur inside the application bounds.

*blur_radius=<float>*
	Sets the background blur radius. Values are clamped to _50_; _0_ disables blur.
	The blur layer remains below the application window and works with both
	_order=above_ and _order=below_. Below-order borders reuse their existing window;
	above-order borders use a companion window. Blur uses a private macOS API and
	may affect performance. Acts as the fallback when a focused-state override is
	not configured. Hidden and non-visible companion windows are released after a
	ten-second grace period unless their target becomes visible again first.

*active_blur_radius=<float>*
	Overrides the background blur radius for the focused window.

*inactive_blur_radius=<float>*
	Overrides the background blur radius for unfocused windows.

*inactive_foreground=<boolean>*
	If _on_, inactive background fill and blur render above inactive application
	windows. Use with _inactive_background_color_ and/or _inactive_blur_radius_
	to dim inactive windows. _off_ is default.

*width=<float>*
	Determines the width of the border. For example, width=5.0 creates a border
	5.0 points wide. For double colors, _width=double(4.0,2.0)_ configures the
	outer and inner widths respectively. A scalar width applies to both layers;
	for a single color, only the first double width is used. Widths must be from
	_0.1_ through _256_ points.

*gap=<float>*
	Sets the outward transparent gap between the window and an outside border.
	The value must be from _0_ through _256_. The default is _0_. Ignored for
	_inside_ borders.

*double_gap=<float>*
	Sets the transparent gap between double-border layers. The value must be
	from _0_ through _256_. The default is _0_.

*position=<position>*
	Either _outside_ (default), _inside_, or _auto_. Inside borders draw within
	the window bounds, making them visible for maximized and edge-to-edge
	windows. Inside borders always use above-window ordering, so
	_position=inside_ overrides _order=below_. _auto_ draws outside, except on
	edges that touch a display, where the border moves inside so it stays
	visible. _auto_ uses the CoreGraphics renderer.

*hidpi=<boolean>*
	If set to _on_, the border will be drawn with retina resolution.

*renderer=<layer|cg>*
	If set to _layer_ (the default), borders are drawn by CoreAnimation and
	need no backing store. _cg_ draws them with CoreGraphics instead, which
	is also the fallback where the former is unavailable.

*ax_focus=<boolean>*
	If set to _on_, the (slower) accessibility API is used to resolve the
	focused window. Enabled automatically if the (parent) process has
	accessibility permissions. Improves compatibility with other tools
	modifying window properties on a system level (e.g. yabai).

*active_only=<boolean>*
	If set to _on_, only focused window receives a border. This reduces backing
	surface use; _inactive_color_ has no visible effect. _off_ is default.

*adaptive_color=<off|active|focus>*
	Colors the focused border from the pixels behind each edge: the display is
	captured with the window excluded, and the frame region behind it is
	sampled. Parts of the frame outside the display are not sampled and keep
	the fallback color; if no display intersects the window, sampling falls
	back to the window's own pixels. _active_ picks black or white per edge;
	_focus_ picks one accent color for the whole border. Requires Screen
	Recording permission and is ignored for _apply-to_ windows and double
	borders. _off_ is default.

*hide_single_window=<boolean>*
	If set to _on_, borders are hidden on a Space that has only one window, and
	appear when a second window arrives. _off_ is default. It also works with
	_active_only_: the focused border is hidden on a one-window Space, and on a
	multi-window Space _active_only_ decides whether one border or all borders
	show.

*toggle=on*
	Toggles all borders without changing their appearance settings. Repeat the
	command to restore borders using their prior width, colors, and options.

*shimmer=<color_list>*
	Animates active-border colors through a comma-separated palette of 2-16
	solid colors. This replaces the configured active color while enabled.

*inactive_animation=<animation_list>*
	Optional animation used by window transitioning from focused to inactive.

*inactive_shimmer=<color_list>*
	Optional independent palette for inactive borders. Without it, inactive
	borders remain static.

*shimmer_duration=<float>*
	Seconds between adjacent shimmer colors, from _1/120_ through _3600_.
	Default: _3.0_.

*shimmer_fps=<float>*
	Shimmer redraw rate from _0.1_ through _120_. Default: _30_.

*stack_color=<color>*, *floating_color=<color>*, *bsp_color=<color>*
	Solid colors used when a window's external state is _stack_, _floating_, or
	_bsp_. State colors override regular and shimmer colors for that window.

*state=<state>*
	Sets an individual window's external state when combined with
	_apply-to=<window_id>_. Use this from yabai signals or other integrations.
	Supported values: _stack_, _floating_, _bsp_, and _none_.

*blacklist=<application_list>*
	The applications specified here are excluded from being bordered.
	Each entry starts with the application name and may optionally append
	_:<regex>_ to match specific window titles using POSIX extended regular
	expressions. Rules without a regex exclude every window of the
	application, while multiple rules for the same application can target
	different titles. For example,
	blacklist="Safari,kitty:^Scratch$,kitty:^Terminus$" excludes all Safari
	windows and kitty windows whose titles match either expression. Window
	titles are read through the accessibility API and are only looked up when
	a rule carries a regex. Without accessibility permission the title rules
	are ignored and only application-level matching applies.

*whitelist=<application_list>*
	Once this list is populated, only windows that match at least one rule are
	considered for a border. If the whitelist is empty (default) it is
	inactive. The format mirrors *blacklist=*: each entry begins with the
	application name and may append _:<regex>_ to target specific window
	titles. Rules without a regex allow every window of that application, and
	the blacklist is evaluated afterwards, so it can still exclude subsets.

If an instance of *borders* is already running, subsequent invocations will
update the existing process with the new arguments.

If no instance of *borders* is running and no arguments are supplied, we try
to execute a file at ~/.config/borders/bordersrc where a configuration command
could be issued. The file is read by _/bin/sh_ and does not need to be executable.

# NOMENCLATURE

*<float>*
	A floating point number.

*<boolean>*
	Either _on_ or _off_.

*<style>*
	Either _round_, _square_, _uniform_, or _none_. _none_ disables borders.

*<position>*
	Either _outside_ or _inside_.

*<state>*
	Either _stack_, _floating_, _bsp_, or _none_.

*<color>*
	A color formatted as _0xAARRGGBB_, where _A_ is the alpha channel, _R_ the
	red channel, _G_ the green channel and _B_ the blue channel. All
	constituents take a base 16 number, i.e. _0-F_.

	Alternatively, a comma separated list of solid colors colors the sides: one
	color for the whole border, two for the top and bottom, or four for the
	top, right, bottom, and left. Sides left out of the list stay transparent.
	For example, _active_color=0xffff0000,0xff0000ff_ draws a red top and a
	blue bottom. _glow(<color>)_ also accepts a comma separated list.

	The color argument can take the special values: ++
	_double(<color>,<color>)_ ++
	_multi(left=0xAARRGGBB,top=0xAARRGGBB,right=0xAARRGGBB,bottom=0xAARRGGBB)_ ++
	_gradient(top_left=0xAARRGGBB,bottom_right=0xAARRGGBB)_ ++
	_gradient(top_right=0xAARRGGBB,bottom_left=0xAARRGGBB)_ ++
	_glow(0xAARRGGBB)_ ++
	_glow(gradient(top_left=0xAARRGGBB,bottom_right=0xAARRGGBB))_ ++
	_glow(gradient(top_right=0xAARRGGBB,bottom_left=0xAARRGGBB))_ ++
(You might need to quote these arguments depending on your shell)
	The first double color is the outer border and the second is the inner
	border. Each can independently be a solid color, glow, gradient, or glowing
	gradient. For example: ++
	_double(glow(gradient(top_left=0xffff0000,bottom_right=0xff0000ff)),glow(0xffffffff))_ ++
	Wrap each nested color independently; _glow(double(...))_ is not supported.
	_multi(...)_ colors each edge independently. All four solid colors are
	required; it cannot be nested inside _double(...)_. Corners use their
	adjacent vertical edge color, as do comma separated lists.

	A glowing gradient uses the gradient color at each point of the glow, so
	every edge glows in its own color instead of one blended average.

*<color_list>*
	A comma-separated list of 2-16 solid _0xAARRGGBB_ colors.

*<application_list>*
	A comma separated list of application rules. Each rule starts with an
	application name and may optionally append _:<regex>_ to match window
	titles. This argument should be quoted.

# BUGS

Report them at https://github.com/FelixKratz/JankyBorders/issues.

# MAINTAINERS

Felix Kratz <felix.kratz@tu-dortmund.de>
