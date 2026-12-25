#pragma once
#include <QIcon>
#include <QImage>

enum class Icon
{
	Side,
	Source,
	Search,
	New,
	More,
	Folder,
	Plus,
	Down,
	Page,
	Close,
	Tree,
	List,
	Settings,
	Back,
	Forward,
	Check,
	Outline,
	Up,
	Moon
};
QIcon symbol(Icon shape, QColor color);
QImage coastline();
QImage localPicture(const QString& path);
