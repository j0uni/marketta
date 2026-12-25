#include "exportdialog.h"
#include "window.h"
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
QDoubleSpinBox* millimeters(QWidget* parent, double least)
{
	auto spin = new QDoubleSpinBox(parent);
	spin->setRange(least, 1200);
	spin->setDecimals(1);
	//: Millimeters
	chrome::setUnit(*spin, tr("%1 mm"));
	return spin;
}
QLabel* note(QWidget* parent, const QString& text)
{
	auto label = new QLabel(text, parent);
	label->setObjectName("note");
	label->setWordWrap(true);
	return label;
}
QHBoxLayout* pair(QWidget* first, const QString& between, QWidget* second)
{
	auto row = new QHBoxLayout;
	row->addWidget(first);
	row->addWidget(new QLabel(between, first->parentWidget()));
	row->addWidget(second);
	row->addStretch();
	return row;
}
void choose(QComboBox* box, const QVariant& value)
{
	box->setCurrentIndex(qMax(0, box->findData(value)));
}
} // namespace

ExportDialog::ExportDialog(QWidget* parent,
						   const ExportOptions& options,
						   const QString& title,
						   const QString& usualTitle,
						   const QString& folder)
  : QDialog(parent)
  , initial(options)
{
	setWindowTitle(tr("Export Options"));
	auto layout = new QVBoxLayout(this);
	auto tabs = new QTabWidget(this);
	tabs->addTab(buildPage(), tr("Page"));
	tabs->addTab(buildStyle(folder), tr("Style"));
	tabs->addTab(buildContents(usualTitle), tr("Content"));
	tabs->addTab(buildCells(), tr("Header and Footer"));
	layout->addWidget(tabs);
	problem = new QLabel(this);
	problem->setObjectName("problem");
	layout->addWidget(problem);
	auto buttons =
	  new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel |
							 QDialogButtonBox::RestoreDefaults,
						   this);
	layout->addWidget(buttons);
	accept = buttons->button(QDialogButtonBox::Ok);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(buttons->button(QDialogButtonBox::RestoreDefaults),
			&QPushButton::clicked,
			this,
			[this] { fill(ExportOptions{}); });
	name->setText(title);
	fill(options);
	for (const auto& box : { paper, direction, header.count, footer.count })
		connect(
		  box, &QComboBox::currentIndexChanged, this, &ExportDialog::sync);
	for (const auto& spin :
		 { paperWidth, paperHeight, left, top, right, bottom })
		connect(spin, &QDoubleSpinBox::valueChanged, this, &ExportDialog::sync);
	for (const auto& box : { ownFont, contents })
		connect(box, &QCheckBox::toggled, this, &ExportDialog::sync);
	chrome::fitTexts(*this, 460);
}
QWidget* ExportDialog::buildPage()
{
	auto host = new QWidget(this);
	auto form = new QFormLayout(host);
	paper = new QComboBox(host);
	paper->setObjectName("paper");
	paper->addItem(tr("Automatic", "paper"), QString{});
	for (const auto& entry : ExportOptions::papers())
		paper->addItem(Label(entry.name).shown, entry.id);
	paper->addItem(tr("Custom", "paper"), "custom");
	form->addRow(tr("Paper"), paper);
	paperWidth = millimeters(host, 50);
	paperHeight = millimeters(host, 50);
	form->addRow(tr("Width and height"), pair(paperWidth, "×", paperHeight));
	direction = new QComboBox(host);
	direction->setObjectName("orientation");
	direction->addItem(tr("Portrait"), false);
	direction->addItem(tr("Landscape"), true);
	form->addRow(tr("Orientation"), direction);
	left = millimeters(host, 0);
	right = millimeters(host, 0);
	top = millimeters(host, 0);
	bottom = millimeters(host, 0);
	form->addRow(tr("Left and right margin"),
				 pair(left,
					  //: Between the fields for two margins
					  tr("and"),
					  right));
	form->addRow(tr("Top and bottom margin"), pair(top, tr("and"), bottom));
	form->addRow(
	  note(host,
		   tr("For PDF files and prints. Automatic is A4 in PDF files "
			  "and the paper of the printer in prints.")));
	return host;
}
QWidget* ExportDialog::buildStyle(const QString& folder)
{
	auto host = new QWidget(this);
	auto form = new QFormLayout(host);
	theme = new QComboBox(host);
	theme->setObjectName("theme");
	theme->addItem(tr("Standard", "theme"), QString{});
	for (const auto& entry : exportThemes(folder))
		theme->addItem(entry.name, entry.id);
	if (!initial.theme.isEmpty() && theme->findData(initial.theme) < 0)
		theme->addItem(tr("Missing: %1").arg(initial.theme.section(':', -1)),
					   initial.theme);
	form->addRow(tr("Theme"), theme);
	ownFont = new QCheckBox(tr("Use another font"), host);
	font = new QFontComboBox(host);
	font->setEditable(false);
	form->addRow(tr("Font"), ownFont);
	form->addRow({}, font);
	fontSize = new QSpinBox(host);
	// One step below the smallest size stands for the size of the theme.
	fontSize->setRange(5, 48);
	//: Pixels
	chrome::setUnit(*fontSize, tr("%1 px"));
	fontSize->setSpecialValueText(tr("From theme"));
	form->addRow(tr("Text size"), fontSize);
	lineHeight = new QDoubleSpinBox(host);
	lineHeight->setRange(0.95, 3);
	lineHeight->setSingleStep(0.05);
	lineHeight->setSpecialValueText(tr("From theme"));
	form->addRow(tr("Line height"), lineHeight);
	form->addRow(
	  note(host,
		   tr("Standard uses the colors of the editor in HTML files. "
			  "Your own themes are CSS files in the export themes "
			  "folder.")));
	return host;
}
QWidget* ExportDialog::buildContents(const QString& usualTitle)
{
	auto host = new QWidget(this);
	auto form = new QFormLayout(host);
	name = new QLineEdit(host);
	name->setObjectName("title");
	name->setPlaceholderText(usualTitle);
	form->addRow(tr("Title of this note"), name);
	numbers = new QCheckBox(tr("Number headings"), host);
	front = new QCheckBox(tr("Show front matter"), host);
	contents = new QCheckBox(tr("Add a table of contents"), host);
	form->addRow(numbers);
	form->addRow(front);
	form->addRow(contents);
	contentsTitle = new QLineEdit(host);
	form->addRow(tr("Heading of the table"), contentsTitle);
	depth = new QSpinBox(host);
	depth->setRange(1, 6);
	depth->setToolTip(tr("Leaves out headings below this level"));
	form->addRow(tr("Heading levels"), depth);
	form->addRow(
	  note(host,
		   tr("The table of contents goes where the note has [TOC], or "
			  "to its beginning.")));
	return host;
}
QWidget* ExportDialog::buildCells()
{
	auto host = new QWidget(this);
	auto form = new QFormLayout(host);
	struct Kind
	{
		Cells* cells;
		const char* name;
		QString title, before, middle, after;
	};
	for (const auto& [cells, id, title, before, middle, after] :
		 { Kind{ &header,
				 "Header",
				 tr("Header"),
				 tr("Header left"),
				 tr("Header center"),
				 tr("Header right") },
		   Kind{ &footer,
				 "Footer",
				 tr("Footer"),
				 tr("Footer left"),
				 tr("Footer center"),
				 tr("Footer right") } })
	{
		auto count = new QComboBox(host);
		count->setObjectName(id);
		count->addItem(tr("None", "header or footer"), 0);
		count->addItem(tr("One cell"), 1);
		count->addItem(tr("Three cells"), 3);
		cells->count = count;
		form->addRow(title, count);
		auto row = new QHBoxLayout;
		for (auto& edit : cells->text)
		{
			edit = new QLineEdit(host);
			row->addWidget(edit);
		}
		cells->text[0]->setAccessibleName(before);
		cells->text[1]->setAccessibleName(middle);
		cells->text[2]->setAccessibleName(after);
		form->addRow(row);
	}
	form->addRow(
	  note(host,
		   tr("{page}, {pages}, {title} and {date} are filled in. For "
			  "PDF files and prints.")));
	return host;
}
void ExportDialog::fill(const ExportOptions& o)
{
	choose(paper, o.paper);
	paperWidth->setValue(o.width);
	paperHeight->setValue(o.height);
	choose(direction, o.landscape);
	left->setValue(o.left);
	right->setValue(o.right);
	top->setValue(o.top);
	bottom->setValue(o.bottom);
	choose(theme, o.theme);
	ownFont->setChecked(!o.fontFamily.isEmpty());
	if (!o.fontFamily.isEmpty())
		font->setCurrentFont(QFont(o.fontFamily));
	fontSize->setValue(o.fontSize ? o.fontSize : fontSize->minimum());
	lineHeight->setValue(o.lineHeight > 0 ? o.lineHeight
										  : lineHeight->minimum());
	numbers->setChecked(o.headingNumbers);
	front->setChecked(o.frontMatter);
	contents->setChecked(o.contents);
	contentsTitle->setText(o.contentsTitle);
	depth->setValue(o.contentsDepth);
	for (const auto& [cells, count, text] :
		 { std::tuple{ &header, o.headerCells, o.header },
		   std::tuple{ &footer, o.footerCells, o.footer } })
	{
		choose(cells->count, count);
		for (size_t i = 0; i < cells->text.size(); ++i)
			cells->text[i]->setText(text.value(qsizetype(i)));
	}
	sync();
}
void ExportDialog::sync()
{
	const bool custom = paper->currentData() == "custom";
	paperWidth->setEnabled(custom);
	paperHeight->setEnabled(custom);
	// Custom paper has its orientation in its measures.
	direction->setEnabled(!custom);
	font->setEnabled(ownFont->isChecked());
	contentsTitle->setEnabled(contents->isChecked());
	depth->setEnabled(contents->isChecked());
	for (const auto cells : { &header, &footer })
	{
		const int count = cells->count->currentData().toInt();
		cells->text[0]->setVisible(count == 3);
		cells->text[1]->setVisible(count > 0);
		cells->text[2]->setVisible(count == 3);
	}
	const auto issue = options().problem();
	problem->setText(issue);
	problem->setVisible(!issue.isEmpty());
	accept->setEnabled(issue.isEmpty());
}
ExportOptions ExportDialog::options() const
{
	ExportOptions o;
	o.paper = paper->currentData().toString();
	o.width = paperWidth->value();
	o.height = paperHeight->value();
	o.landscape = direction->currentData().toBool();
	o.left = left->value();
	o.right = right->value();
	o.top = top->value();
	o.bottom = bottom->value();
	o.theme = theme->currentData().toString();
	if (ownFont->isChecked())
		o.fontFamily = font->currentFont().family();
	if (fontSize->value() > fontSize->minimum())
		o.fontSize = fontSize->value();
	if (lineHeight->value() > lineHeight->minimum())
		o.lineHeight = lineHeight->value();
	o.headingNumbers = numbers->isChecked();
	o.frontMatter = front->isChecked();
	o.contents = contents->isChecked();
	o.contentsTitle = contentsTitle->text();
	o.contentsDepth = depth->value();
	const auto read = [](const Cells& cells, int& count, QStringList& text)
	{
		count = cells.count->currentData().toInt();
		text.clear();
		for (const auto& edit : cells.text)
			text.append(edit->text());
	};
	read(header, o.headerCells, o.header);
	read(footer, o.footerCells, o.footer);
	return o;
}
QString ExportDialog::title() const
{
	return name->text().trimmed();
}

std::optional<ExportJob> Window::exportJob()
{
	ExportJob job;
	job.options = exportOptions();
	const auto css = exportThemeCss(job.options.theme);
	if (!css)
	{
		error(
		  tr("The export theme %1 cannot be read. Choose another one in File › "
			 "Export › Export Options.")
			.arg(job.options.theme.section(':', -1)));
		return std::nullopt;
	}
	job.css = *css;
	const auto& page = editor();
	job.title = page.exportTitle.isEmpty()
				  ? QFileInfo(page.name()).completeBaseName()
				  : page.exportTitle;
	return job;
}
void Window::chooseExportOptions()
{
	auto& page = editor();
	ExportDialog dialog(this,
						exportOptions(),
						page.exportTitle,
						QFileInfo(page.name()).completeBaseName());
	if (dialog.exec() != QDialog::Accepted)
		return;
	exportOptions() = dialog.options();
	page.exportTitle = dialog.title();
	if (!isolated)
		exportOptions().save();
}
void Window::openExportThemes()
{
	const auto place = exportThemeFolder();
	if (isolated)
		return;
	if (!QDir().mkpath(place) ||
		!QDesktopServices::openUrl(QUrl::fromLocalFile(place)))
		error(tr("Could not open the folder %1").arg(place));
}
