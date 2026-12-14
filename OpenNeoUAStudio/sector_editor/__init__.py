"""Native SET.SDF authoring; pure format readers do not require Qt."""

__all__ = ["SectorEditorWindow"]

def __getattr__(name):
    if name == "SectorEditorWindow":
        from .window import SectorEditorWindow
        globals()[name] = SectorEditorWindow
        return SectorEditorWindow
    raise AttributeError(name)
