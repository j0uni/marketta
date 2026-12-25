#pragma once
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <functional>

// Runs the user's upload program, one picture at a time. The program gets the
// arguments of PicGo: u and the path of the picture.
class Uploader final : public QObject
{
	Q_OBJECT
  public:
	struct Result
	{
		// The address, or why there is none.
		QString address, error;
		bool canceled = false;
	};
	using Done = std::function<void(const Result&)>;
	explicit Uploader(QObject* parent);
	~Uploader() override;
	void upload(const QString& file, const Done& done);
	[[nodiscard]] bool busy() const { return !queue.isEmpty(); }
	// Stops the running upload and forgets the waiting ones.
	void cancel();
	// The address in the output of PicGo or of a script that prints only it.
	static QString address(const QString& output);
	int timeout = 60000;

  signals:
	void changed(bool busy);

  private:
	void start();
	void finish(const Result& result);
	struct Job
	{
		QString file;
		Done done;
	};
	QList<Job> queue;
	QProcess process;
	QTimer limit;
	bool late = false;
	// The process of a canceled upload is still ending.
	bool stopping = false;
};
