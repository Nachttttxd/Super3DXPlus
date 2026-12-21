Fonts the converters fall back on when the system has none of their own (tools/sysdeps.py find_font looks here last): a phone in Termux
then needs no font packages.

- `DejaVuSans-Bold.ttf`: DejaVu Sans Bold, unchanged (LICENSE-DejaVu.txt).
- `Super3DXInfoCJK-Regular.otf`: a subset of Noto Sans CJK JP Regular holding only the characters of tools/infopage.py's page (and ASCII),
  renamed as the SIL Open Font License asks of a modified font (LICENSE-NotoSansCJK.txt). Made with fontTools' subsetter; to make it again after
  the page's text changes, subset NotoSansCJK-Regular.ttc (font 0) to the characters of infopage.py's strings.
