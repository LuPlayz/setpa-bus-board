"""Put the 24 x 30 in base sheets on a standard 24 x 36 in poster page, unscaled.

Print shops that only offer 24 x 36 can print these at 100%; the board sits at the
top of the sheet and the bottom 6 in, below the printed cut line, is trimmed off.

    python3 pad_to_24x36.py
"""
import io, os
from pypdf import PdfReader, PdfWriter, Transformation
from reportlab.pdfgen import canvas

HERE = os.path.dirname(os.path.abspath(__file__))
W, H, BOARD_H = 24 * 72, 36 * 72, 30 * 72

def pad(src, dst):
    buf = io.BytesIO()
    c = canvas.Canvas(buf, pagesize=(W, H))
    c.setFont("Helvetica", 14)
    c.setDash(6, 6); c.setLineWidth(1); c.line(0, H - BOARD_H, W, H - BOARD_H)     # cut line, 30 in from the top
    c.drawCentredString(W / 2, H - BOARD_H - 40, "CUT ALONG THE DASHED LINE AND DISCARD THIS STRIP  -  PRINT AT 100%, DO NOT SCALE TO FIT")
    c.setDash(); c.line(72, 150, 72 + 12 * 72, 150)                                  # check ruler
    c.drawString(72, 160, "This line must measure exactly 12 inches. If it does not, the print was scaled.")
    c.save(); buf.seek(0)
    page = PdfReader(buf).pages[0]
    board = PdfReader(src).pages[0]
    page.merge_transformed_page(board, Transformation().translate(0, H - BOARD_H))
    out = PdfWriter(); out.add_page(page)
    with open(dst, "wb") as f: out.write(f)
    print("wrote", os.path.relpath(dst, HERE))

pad(os.path.join(HERE, "bus-board-base-24x30.pdf"), os.path.join(HERE, "bus-board-base-on-24x36.pdf"))
pad(os.path.join(HERE, "variants", "classic-no-streets", "bus-board-base-24x30.pdf"),
    os.path.join(HERE, "variants", "classic-no-streets", "bus-board-base-on-24x36.pdf"))
