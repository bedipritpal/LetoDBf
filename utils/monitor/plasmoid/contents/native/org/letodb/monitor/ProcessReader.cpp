#include <QProcess>
#include <QQmlExtensionPlugin>
#include <QStringList>
#include <qqml.h>

class ProcessReader : public QObject
{
   Q_OBJECT
   Q_PROPERTY( QString program READ program WRITE setProgram NOTIFY commandChanged )
   Q_PROPERTY( QStringList arguments READ arguments WRITE setArguments NOTIFY commandChanged )

public:
   explicit ProcessReader( QObject * parent = nullptr ) : QObject( parent )
   {
      connect( &m_process, &QProcess::readyReadStandardOutput, this, [ this ] {
         m_buffer += QString::fromUtf8( m_process.readAllStandardOutput() );
         qsizetype end;
         while( ( end = m_buffer.indexOf( QLatin1Char( '\n' ) ) ) >= 0 )
         {
            QString line = m_buffer.left( end );
            m_buffer.remove( 0, end + 1 );
            if( line.endsWith( QLatin1Char( '\r' ) ) )
               line.chop( 1 );
            if( ! line.isEmpty() )
               emit lineReceived( line );
         }
         if( m_buffer.size() > 8192 )
         {
            m_buffer.clear();
            emit processError( tr( "Helper output line exceeded 8192 characters" ) );
         }
      } );

      connect( &m_process, &QProcess::readyReadStandardError, this, [ this ] {
         const QString message = QString::fromUtf8( m_process.readAllStandardError() ).trimmed();
         if( ! message.isEmpty() )
            emit processError( message );
      } );

      connect( &m_process, &QProcess::errorOccurred, this, [ this ]( QProcess::ProcessError error ) {
         if( error == QProcess::FailedToStart )
            emit processError( m_process.errorString() );
      } );

      connect( &m_process, qOverload< int, QProcess::ExitStatus >( &QProcess::finished ),
               this, [ this ]( int code, QProcess::ExitStatus status ) {
         const QString line = m_buffer.trimmed();
         m_buffer.clear();
         if( ! line.isEmpty() )
            emit lineReceived( line );
         emit finished( code, status == QProcess::NormalExit );
      } );
   }

   QString program() const { return m_program; }
   QStringList arguments() const { return m_arguments; }

   void setProgram( const QString & value )
   {
      if( m_program != value )
      {
         m_program = value;
         emit commandChanged();
      }
   }

   void setArguments( const QStringList & value )
   {
      if( m_arguments != value )
      {
         m_arguments = value;
         emit commandChanged();
      }
   }

   Q_INVOKABLE void start()
   {
      if( m_process.state() == QProcess::NotRunning && ! m_program.isEmpty() )
      {
         m_buffer.clear();
         m_process.setProgram( m_program );
         m_process.setArguments( m_arguments );
         m_process.start( QIODevice::ReadOnly );
      }
   }

   Q_INVOKABLE void stop()
   {
      if( m_process.state() != QProcess::NotRunning )
      {
         m_process.terminate();
         if( ! m_process.waitForFinished( 1000 ) )
         {
            m_process.kill();
            m_process.waitForFinished( 1000 );
         }
      }
   }

signals:
   void commandChanged();
   void lineReceived( const QString & line );
   void processError( const QString & message );
   void finished( int exitCode, bool normalExit );

private:
   QProcess m_process;
   QString m_program;
   QStringList m_arguments;
   QString m_buffer;
};

class LetoMonitorPlugin final : public QQmlExtensionPlugin
{
   Q_OBJECT
   Q_PLUGIN_METADATA( IID "org.qt-project.Qt.QQmlExtensionInterface" )

public:
   void registerTypes( const char * uri ) override
   {
      qmlRegisterType< ProcessReader >( uri, 1, 0, "ProcessReader" );
   }
};

#include "ProcessReader.moc"
