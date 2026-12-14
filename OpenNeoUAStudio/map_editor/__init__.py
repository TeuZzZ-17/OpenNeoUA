"""Integrated Urban Assault Map Editor; load widgets only when requested."""

__all__ = ["create_window", "main"]

def __getattr__(name):
    if name in __all__:
        from .editor import create_window, main
        globals().update(create_window=create_window, main=main)
        return globals()[name]
    raise AttributeError(name)
