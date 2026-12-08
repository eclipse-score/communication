"""Helpers for the experimental SOME/IP daemon flag."""

visibility(["//..."])

SOMEIP_DAEMON_ENABLED_ONLY = select({
    "//score/someip/flags:someip_daemon_enabled": [],
    "//conditions:default": ["@platforms//:incompatible"],
})

def if_someip_daemon_enabled(labels):
    """Returns labels only when the SOME/IP daemon is enabled."""
    return select({
        "//score/someip/flags:someip_daemon_enabled": labels,
        "//conditions:default": [],
    })
