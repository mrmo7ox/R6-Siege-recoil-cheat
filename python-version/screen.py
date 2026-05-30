import sys
from PyQt6.QtWidgets import QApplication, QWidget
from PyQt6.QtCore import Qt, QRect, QPoint
from PyQt6.QtGui import QPainter, QColor


class SnippingWidget(QWidget):
    def __init__(self):
        super().__init__()
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint | Qt.WindowType.WindowStaysOnTopHint
        )
        self.setWindowState(Qt.WindowState.WindowFullScreen)
        self.setCursor(Qt.CursorShape.CrossCursor)
        screen = QApplication.primaryScreen()
        self.desktop_screenshot = screen.grabWindow(0)
        self.begin = QPoint()
        self.end = QPoint()
        self.is_selecting = False

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.drawPixmap(self.rect(), self.desktop_screenshot)
        overlay_color = QColor(0, 0, 0, 120)
        painter.fillRect(self.rect(), overlay_color)
        if self.is_selecting:
            selection_rect = QRect(self.begin, self.end).normalized()
            painter.drawPixmap(selection_rect, self.desktop_screenshot, selection_rect)
            painter.setPen(QColor(255, 0, 0))
            painter.drawRect(selection_rect)

    def mousePressEvent(self, event):
        if event.button() == Qt.MouseButton.LeftButton:
            self.begin = event.pos()
            self.end = self.begin
            self.is_selecting = True
            self.update()

    def mouseMoveEvent(self, event):
        if self.is_selecting:
            self.end = event.pos()
            self.update()

    def mouseReleaseEvent(self, event):
        if event.button() == Qt.MouseButton.LeftButton:
            self.is_selecting = False
            selection_rect = QRect(self.begin, self.end).normalized()
            x, y = selection_rect.left(), selection_rect.top()
            w, h = selection_rect.width(), selection_rect.height()
            cropped_image = self.desktop_screenshot.copy(selection_rect)
            cropped_image.save("my_snip.png")
            print("Saved exactly what you selected to 'my_snip.png'")
            self.close()


if __name__ == "__main__":
    app = QApplication(sys.argv)
    snipper = SnippingWidget()
    snipper.show()
    sys.exit(app.exec())
